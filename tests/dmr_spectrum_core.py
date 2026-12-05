"""Channel-oriented (NOT conformance-calibrated) PSD, OBW and ACP measurements.

Analysis input: frequency-centered, *wideband*, complex IQ, 48 kS/s.
Carrier at 0 Hz. Adjacent channel centers are +/- 12.5 kHz.
Measurements require raw IQ upstream of any narrow DMR channel filter.
"""
from collections import deque
import numpy as np

FS = 48000
DISPLAY_HALF_HZ = 12500
DISPLAY_FLOOR_DB = -100
WATERFALL_MAX_DB = -50
DISPLAY_TICKS_KHZ = (-12.5, -6.25, 0, 6.25, 12.5)
CHANNEL_HALF_HZ = 6250.0
ADJACENT_CENTER_HZ = 12500.0
OBW_SEARCH_HALF_HZ = 10000.0


def power_db(power):
    return float(10.0 * np.log10(max(float(power), 1e-30)))


def integrate(psd, freqs, lo, hi):
    mask = (freqs >= lo) & (freqs < hi)
    if not np.any(mask):
        return 0.0
    return float(np.sum(psd[mask]) * (freqs[1] - freqs[0]))


def occupied_99(psd, freqs, search_half_hz=OBW_SEARCH_HALF_HZ):
    """99% integrated power width, after baseline subtraction, inside search window.

    OBW is only a *windowed estimate*; energy outside the window cannot be counted.
    """
    mask = (np.abs(freqs) <= search_half_hz)
    powers = np.maximum(psd[mask], 0)
    f = freqs[mask]
    total = float(np.sum(powers))
    if len(f) < 2 or total <= 0:
        return float('nan'), float('nan'), float('nan')
    cum = np.cumsum(powers) / total
    lo = float(np.interp(0.005, cum, f))
    hi = float(np.interp(0.995, cum, f))
    return hi - lo, lo, hi


def measure_spectrum(psd, fs=FS, nfft=None):
    """Power ratios integrated across fixed channel intervals (not dBm).

    PSD: mean-square complex baseband power per Hz. Adjacent-channel ratios
    include receiver noise; these represent a *measurement floor* and do NOT
    prove compliance at low ACP.
    """
    p = np.asarray(psd, dtype=np.float64)
    nfft = len(p) if nfft is None else int(nfft)
    f = np.fft.fftshift(np.fft.fftfreq(nfft, 1.0 / fs))
    if len(f) != len(p):
        raise ValueError('wrong PSD length')
    noise_mask = (np.abs(f) >= 20500) & (np.abs(f) <= 22000)
    floor = float(np.median(p[noise_mask])) if np.any(noise_mask) else float(np.median(p))
    corrected = np.maximum(p - floor, 0.0)
    central = integrate(p, f, -CHANNEL_HALF_HZ, CHANNEL_HALF_HZ)
    lower = integrate(p, f, -18750.0, -6250.0)
    upper = integrate(p, f, +6250.0, +18750.0)
    corrected_lower = integrate(corrected, f, -18750.0, -6250.0)
    corrected_upper = integrate(corrected, f, +6250.0, +18750.0)
    obw, lo99, hi99 = occupied_99(corrected, f)
    ratio = lambda x: power_db(x) - power_db(central)
    return {
        'frequencies_hz': f,
        'psd_dbfs_hz': 10 * np.log10(np.maximum(p, 1e-30)),
        'obw99_hz': obw,
        'obw99_low_hz': lo99,
        'obw99_high_hz': hi99,
        'acp_lower_dbc': ratio(lower),
        'acp_upper_dbc': ratio(upper),
        'out_of_channel_dbc': ratio(corrected_lower + corrected_upper),
        'noise_floor_dbfs_hz': power_db(floor),
        'channel_power_dbfs': power_db(central),
        'floor_limited': (lower < floor * 12500.0 * 4.0 or upper < floor * 12500.0 * 4.0),
    }


class SpectrumEngine:
    def __init__(self, fs=FS, nfft=4096, threshold_db=-37.0, avg_frames=12):
        self.fs = float(fs)
        self.nfft = int(nfft)
        self.hop = self.nfft // 2
        self.on_power = 10.0 ** (float(threshold_db) / 10.0)
        self.window = np.hanning(nfft).astype(np.float64)
        self.window_norm = float(np.sum(self.window**2))
        self.buf = np.empty(0, dtype=np.complex64)
        self.gate_buf = np.empty(0, dtype=np.complex64)
        self.spectra = deque(maxlen=int(avg_frames))
        self.active_frames = 0
        self.total_frames = 0
        frequencies = np.fft.fftshift(np.fft.fftfreq(self.nfft, 1 / self.fs))
        edges = np.linspace(-DISPLAY_HALF_HZ, DISPLAY_HALF_HZ, min(512, self.nfft) + 1)
        self.display_edges = np.searchsorted(frequencies, edges)


    def set_threshold_db(self, threshold_db):
        self.on_power = 10.0 ** (float(threshold_db) / 10.0)

    def process(self, samples, gate_samples=None, waterfall_row=None):
        """Return new measurement; gate on narrow-channel IQ, not adjacent signals."""
        x = np.asarray(samples, dtype=np.complex64)
        g = x if gate_samples is None else np.asarray(gate_samples, dtype=np.complex64)
        count=min(len(x),len(g))
        self.buf = np.concatenate((self.buf, x[:count]))
        self.gate_buf = np.concatenate((self.gate_buf, g[:count]))
        out = None
        while len(self.buf) >= self.nfft and len(self.gate_buf) >= self.nfft:
            seg = self.buf[:self.nfft]
            gate = self.gate_buf[:self.nfft]
            self.buf = self.buf[self.hop:]
            self.gate_buf = self.gate_buf[self.hop:]
            pwr = float(np.mean(np.abs(gate) ** 2))
            self.total_frames += 1
            publish_row = waterfall_row is not None and self.total_frames % 2 == 1
            if pwr < self.on_power and not publish_row:
                continue
            v = np.fft.fftshift(np.fft.fft(seg * self.window))
            psd = np.abs(v)**2 / (self.fs * self.window_norm)
            if publish_row:
                # Bin over equal frequency intervals in linear power before taking dB.
                edges = self.display_edges
                # Summing within the visible slice avoids including out-of-view bins.
                bins = psd[edges[0]:edges[-1]]
                if len(bins) and np.all(np.diff(edges) > 0):
                    power = np.add.reduceat(bins, edges[:-1] - edges[0]) / np.diff(edges)
                else:
                    power = psd[np.minimum(edges[:-1], len(psd)-1)]
                db = 10 * np.log10(np.maximum(power, 1e-30))
                fraction = (db - DISPLAY_FLOOR_DB) / (WATERFALL_MAX_DB - DISPLAY_FLOOR_DB)
                waterfall_row(np.rint(255 * np.clip(fraction, 0, 1)).astype(np.uint8))
            if pwr < self.on_power:
                continue
            self.spectra.append(psd)
            self.active_frames += 1
            if self.active_frames % 2 == 0:
                out = measure_spectrum(np.mean(np.stack(tuple(self.spectra)), axis=0), self.fs)
                out['power_dbfs'] = power_db(pwr)
                out['active_frames'] = self.active_frames
        return out
