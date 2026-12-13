# M8 manual modulation frequency response and level sweep

Open **Transfer Analysis** and select **FM input…**. Use **Wide** when
the source provides it and the required modulation frequencies fit the
receive band. The measurement uses the gated real 48 kS/s discriminator
samples and the harmonic fit from [M7](modulation-analysis-m7.md).
DMR or M17 sync is unnecessary.

## Capture a point

1. Set the external audio source to a steady sine wave. Set **Target
   modulation** to its expected frequency. Frequency suggestions are
   offered when the usable receive band is known and include the
   applicable points from 20, 50, 100, 250, 500, 700, 1000, 2400, 4800
   and 8000 Hz. They use the FM path's estimated passband. Actual
   calibrated response still depends on the RF source and receive path.
2. Enter the input voltage in V RMS with **Measured externally** for an
   independently measured value or **Nominal** for the generator setting.
   **Unrecorded** is available for a frequency response where the
   operator keeps the input constant without recording its value.
3. Set **Settling time** and click **Capture point** while reception or
   replay is running. Acquisition starts with a fresh FFT window. After
   the first complete window, the configured settling delay is counted
   in 48 kS/s samples. The next eligible complete window supplies the
   capture. A gated discontinuity restarts settling.
4. Select a row to repeat or delete it. **Repeat point** uses the row's
   saved input conditions and replaces it after capture. **Cancel capture**
   leaves the previous data available. Leaving the view or ending
   reception cancels a pending capture and keeps the saved points.

The sweep uses a 16,384-sample Hann FFT. Each FFT window covers about
341 ms. Plan at least two such windows plus the selected settling delay
for every tone. **Capture point** and the other controls are manual.
Absolute phase requires a synchronously recorded input reference.

## Frequency response and level sweep

For **Frequency response**, hold the external input voltage constant
while changing frequency. The plot uses a logarithmic frequency axis
and `20*log10(A1/Aref)`, where A1 is fitted fundamental deviation in
Hz RMS. The default reference is the valid point closest to 1 kHz
within ±10 Hz, or the first valid point if none falls within that
interval. **Use as reference** explicitly selects a different valid
point. **Auto reference** restores the default selection.

Only points on the same FM path and with matching receive bandwidth
limits are compared. Voltage provenance must match and recorded
voltages must be within 1% of the reference. For unrecorded voltages,
the comparison assumes the operator held the voltage constant.
The table reports `A1 / V` in Hz RMS per V RMS when the input voltage
was measured externally.

For **Level sweep**, keep the tone frequency fixed and change its
voltage for each point. The plot shows A1 in Hz RMS against the
entered V RMS for the current target frequency. Nominal and measured
voltages form separate curves.

The table contains measured frequency, A1, AC RMS deviation, both
peak deviations around the carrier estimate, H2 and H3 in dBc, THD
and its highest valid harmonic, carrier offset, usable bandwidth, UTC
capture time and a quality status. Missing usable harmonics are blank.
A band-limited point can provide a valid A1 and a partial THD to its
stated harmonic count. A weak or unstable tone can fail the fundamental
quality check. Points with a target mismatch, unreliable tone or a
fundamental outside the usable band are excluded from curve calculations.

## Export and reuse

**Sweep files → Export JSON…** saves the entire sweep, including both
sweep types, reference selection, voltage provenance, profile, source
file or RTL device, RF frequency when available, gain settings, FM
path, FFT settings and sample intervals. Each point has a UTC capture
time. For replay, this is when the operator captured the point. The
48 kS/s interval is indexed from the FM stream's start or reset.
`first_iq_pair` and `fm_sample_at_first_iq_pair` record the IQ and FM
counters at the start of the IQ block where the FFT was armed.
Schema version 1 uses JSON `null` for unavailable fields.

**Import JSON…** restores an exported dataset for display and further
captures. **Export CSV…** writes UTF-8 table data and interval/source
columns with decimal points and empty fields for unavailable values.
The optional peak and AC RMS fields are also available in the existing
`dmr_replay --fm-spectrum` JSONL output.

## Verification and desktop acceptance

```sh
ctest --test-dir build/m0-audit/cmake --output-on-failure -R fm_sweep
python3 tests/test_fm_sweep_replay.py --fixtures build/m8-fixtures
```

The generated files model a first-order low-pass with a 1 kHz corner
and 20 kHz RMS/V RMS gain before the filter. With **Wide** selected,
capture points from the corresponding files at the indicated voltages.

| File | Expected A1 | Expected relationship |
| --- | ---: | --- |
| `fm-1000hz-0.1v.cf32` | 1414 Hz RMS | Frequency-response reference |
| `fm-500hz-0.1v.cf32` | 1789 Hz RMS | +2.04 dB relative to 1 kHz |
| `fm-1000hz-0.05v.cf32` | 707 Hz RMS | −6.02 dB relative to 0.1 V at 1 kHz |

Open the 1 kHz/0.1 V file first, set the target and voltage, and capture
a point. Restart the replay after configuring if it has already ended.
Open the 500 Hz file for the second frequency-response point. Check
the curve, explicitly choose the alternate reference, and repeat or
delete a point. Use the two 1 kHz files in **Level sweep**. Export both
formats and reopen the JSON to verify that the reference and numerical
readouts are restored.

The baseband test checks the analytic low-pass at all ten proposed
frequencies and the gain ratio of a two-to-one level change within
±0.3 dB. It also checks settling across gaps, noisy input, frequency
mismatch and band limitation. The Qt test replays the synthetic low-pass
through the RF frontend, captures points without sync, checks reference,
repeat and delete, captures a nominal level point, and round-trips JSON
and CSV through the export code.

The same files measured through the Wide IQ replay path gave 1413.527,
1788.724 and 706.479 Hz RMS for the reference, 500 Hz and half-voltage
cases respectively. Relative results were +2.045 dB and −6.024 dB.

## Linux replay load

CMake Release used the 60 s M2 Raw DMR recording at 1,024 kS/s and the
60.22 s M0 Channel IQ M17 fixture at 48 kS/s. Audio was disabled. The
profiles each used four efficiency cores of the same Intel Core
i7-1255U, with disjoint CPU sets. Each configuration ran once per
profile. DSP worker percentages are relative to one logical CPU.

| Profile | Mode | Wall time (s) | DSP workers total (%) | FM FFT worker (%) |
| --- | --- | ---: | ---: | ---: |
| DMR | M7, transfer off | 60.02 | 7.88 | — |
| DMR | M8, transfer off | 60.08 | 8.07 | — |
| DMR | M8, Wide transfer view | 60.02 | 8.26 | 0.25 |
| M17 | M7, transfer off | 60.24 | 2.34 | — |
| M17 | M8, transfer off | 60.20 | 2.33 | — |
| M17 | M8, Narrow transfer view | 60.23 | 2.57 | 0.18 |

All runs kept up with the file input. The transfer view may produce
intermittent windows on the recorded digital signals. A separate
continuous-tone benchmark used the M8 16,384-point FFT and harmonic fit
on a synthetic 1 kHz signal. Three offline runs of 60 s of input took
0.2086 s median (0.2084–0.2113 s) to process. Local benchmark harnesses
and logs are under `build/m8-verification/`.
