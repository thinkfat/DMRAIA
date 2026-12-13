# M7 FM baseband spectrum and harmonic distortion

Open **FM Analysis → Baseband spectrum**. The measurement uses the real,
gated 48 kS/s discriminator output before the receiver pulse filter.
**FM input…** selects Narrow or Wide and provides the power gate and RF
planning parameters. Prefer Wide when characterizing transmitter
harmonics if the source bandwidth and adjacent signals permit it.

## Controls and readouts

- FFT length is 512 through 16,384 samples in powers of two. Hann is the
  default. Rectangular, Hamming, Blackman, and Blackman–Harris are
  available. The horizontal axis runs from 0 to 24 kHz. The vertical
  axis shows dB relative to 1 Hz RMS of frequency deviation.
- **Remove DC** subtracts each window's arithmetic mean before tapering.
  The harmonic fit always includes a DC term. The display option keeps
  the raw discriminator stream and the harmonic fit intact.
- **Power averages** combines consecutive non-overlapping FFT frames in
  linear power. Values appear as the batch fills. The next batch starts
  after the configured count, up to 32. For each harmonic, mean squared
  RMS is averaged before converting to amplitude or dBc. A gate gap,
  source reset, changed settings, detectable fundamental shift greater
  than one quarter bin or changed usable harmonic count starts a new
  batch. Samples across a gap cannot complete the same FFT.
- **Auto fundamental** selects the strongest credible FFT component and
  refines its frequency on a Hann-tapered DTFT around the peak. The
  detector compares the peak with the median spectral floor and the
  total AC power. The fitted fundamental must also clear the power
  checks. The strongest component can be a harmonic of the intended
  tone. Enter the known fundamental manually in that case. The manual
  frequency is used as entered and passes the fit power checks.
  The estimator needs at least six cycles per FFT and keeps a two-bin
  guard below Nyquist.
- The table shows A1 and H2…HN in Hz RMS, plus H2…HN in dBc relative to
  the fitted fundamental. Amber markers show the measurable harmonic
  positions, and shading marks the range beyond the estimated usable
  band. The controls are saved under `gui/fm_spectrum/`.

## FFT scaling and distortion

For the unnormalized DFT `X[k]` of the tapered samples, the one-sided
bin amplitude is

```text
CG       = sum(w) / NFFT
ENBW_Hz  = Fs * sum(w²) / sum(w)²
RMS[k]   = sqrt(c[k]) * abs(X[k]) / sum(w)
PSD[k]   = RMS[k]² / ENBW_Hz
```

Here `c[k]` is 2 in interior positive-frequency bins and 1 at DC and
Nyquist. A bin-centered sine reads its RMS at its bin center. The bin
amplitude of an off-bin sine spreads across bins. PSD in
Hz²/Hz, integrated with the FFT bin spacing, gives the window-weighted
mean-square baseband value. The plot uses bin RMS amplitude, and the CSV
also includes the PSD. These are deviation units of the FM baseband.

Harmonic amplitudes use a joint least-squares fit to DC and the sines
and cosines at integer multiples of the selected fundamental. The fit
uses the samples before the display taper. For sine and cosine
coefficients `a[k]` and `b[k]`, `A[k] = hypot(a[k], b[k]) / sqrt(2)`.

```text
Hk_dBc = 20 * log10(A[k] / A[1])
THD_%  = 100 * sqrt(sum(A[k]², k = 2…N)) / A[1]
```

The usable upper frequency is the lesser of the baseband limit and
the RF half-range remaining after allowing for the absolute measured
carrier offset and the larger of measured or declared peak deviation.
Harmonic readout leaves an additional one-bin margin inside this limit.
A requested harmonic outside the usable band has an unavailable
amplitude and dBc. The displayed `N` is the highest harmonic actually
used in THD. If only H1 is measurable, THD is unavailable. The GUI
flags a limited result and identifies when the RF bandwidth of the
source is unknown. A filtered IQ recording or a Narrow tap can
attenuate the upper harmonics and bias THD.

## Replay export

Keep the existing `--fm-analysis DIR` options and add `--fm-spectrum`.
An example using the same synthetic FM input as the tests follows.

```sh
python3 -c 'from pathlib import Path; import runpy; runpy.run_path("tests/test_fm_spectrum_replay.py")["fixture"](Path("build/m7-distorted.cf32"), distorted=True, seconds=4)'
build/m0-audit/cmake/dmr_replay build/m7-distorted.cf32 \
  --raw-rate 256000 --raw-format cf32 --tuner-offset 96000 \
  --fm-analysis build/m7-spectrum --fm-only --fm-path wide \
  --fm-spectrum --fm-fft-size 4096 --fm-fft-window hann \
  --fm-fft-averages 2 --fm-fft-dc remove --fm-fundamental-hz auto \
  --fm-harmonics 10 --fm-peak-hz 1100 --fm-modulation-hz 10000
```

- `fm_spectrum.jsonl` contains schema-versioned readings with frame and
  averaging sample intervals, segment, FFT/window normalization,
  protocol, usable bandwidth, fitted fundamental, harmonics and THD.
  Unavailable results use JSON `null`.
- `fm_spectrum.csv` contains the last complete spectrum with its
  sample interval, frequency, bin RMS amplitude and PSD. The CSV
  contains a header when no complete FFT is available.
- Source, gate, tuning, and FM tap metadata are in the existing
  `metadata.json`. The usual raw FM and interval files keep their formats.
  Changing the IQ input block size produced byte-identical M7 files
  for the same signal and configuration.

## Verification and desktop acceptance

```sh
ctest --test-dir build/m0-audit/cmake --output-on-failure -R fm_spectrum
build/m0-audit/cmake/dmr_analyzer build/m7-distorted.cf32
```

For the desktop check, open **FM Analysis → Baseband spectrum**, choose
**Wide** under **FM input…**, and restart the short replay if necessary.
With FFT length 4096, Hann and automatic detection, expect the
fundamental at about 1 kHz and visible amber markers at integer
multiples. H2 is near −26.02 dBc, H3 near −33.98 dBc, and THD near
5.385%. Switching to Narrow with a smaller RF bandwidth should reduce
N, flag bandwidth limitation, and leave the affected levels blank.
Changing FFT length should clear the trace until a full window arrives.

Direct baseband tests used a bin-centered tone and two off-bin tones
near 1 kHz. The fixtures with H2 = 5% and H3 = 2% met ±0.1 percentage
point THD and ±0.3 dB harmonic tolerances in both manual and automatic
modes. Pure baseband sinusoids stayed below 0.1% THD. Tests cover
coherent gain, ENBW, DC and Nyquist normalization, power averaging
and interruptions. Raw Wide IQ at 256 kS/s measured 0.057695% THD for
the pure input and 5.433578% with the injected harmonics. The
narrower path with a 10 kHz IQ setting only qualified through H2.

## Linux replay load

A CMake Release comparison used the 60 s M2 Raw DMR recording at
1,024 kS/s and the 60.22 s M0 Channel IQ M17 fixture at 48 kS/s.
Audio was disabled. The profiles ran on disjoint sets of four efficiency
cores of the same Intel Core i7-1255U. Each configuration ran once per
profile. DSP percentages sum the worker CPU loads and are relative to one
logical CPU. Active runs used the default 4096-point FFT.

| Profile | Mode | Wall time (s) | DSP workers total (%) | FM FFT worker (%) |
| --- | --- | ---: | ---: | ---: |
| DMR | M6, FM off | 60.01 | 7.63 | — |
| DMR | M7, FM off | 59.93 | 7.61 | — |
| DMR | M7, Wide spectrum | 60.09 | 7.41 | 0.22 |
| M17 | M6, FM off | 60.21 | 2.33 | — |
| M17 | M7, FM off | 60.23 | 2.29 | — |
| M17 | M7, Narrow spectrum | 60.19 | 2.49 | 0.18 |

The file runs kept up with the inputs. The RF recordings exercise
gating and spectrum updates with intermittent or absent stable tones.
A separate compute-only benchmark used a continuous synthetic 1 kHz
baseband signal with H2 and H3, and ran automatic detection and the
harmonic fit on every frame. Three 60 s input runs took a median
0.2894 s (0.2890–0.2894 s) per run on one efficiency core, with
5.3852% THD. Local logs and benchmark harnesses are in
`build/m7-verification/`.
