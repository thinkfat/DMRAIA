# M10 static FM characteristic and dynamic transfer response

Open [FM reference and residual](modulation-analysis-m9.md) from
**View**, analyze an IQ file and its TX symbol CSV, and select
**Transfer characteristic…**. The static and dynamic views share
the valid, time-aligned FM samples from M9. The analysis retains
the measured deviations in Hz before the M9 affine correction,
so offset, gain and signal distortion remain visible.

**Reference** selects the aligned nominal TX waveform or the
aligned RX-model waveform. The RX model includes the configured
digital DDC and discriminator response. Its input gain and carrier
are the values supplied in the TX reference CSV. The dynamic
response is the **best linear approximation for the given excitation
and reference**. A recording captures the combined response of
transmitter, channel, SDR and the applicable signal processing.
Separating those contributions requires independent calibration.

## Static characteristic

The scatter plot pairs reference deviation `x` with measured
deviation `y`. The table uses equally spaced reference bins. Each
populated bin reports the count, mean measured deviation, population
standard deviation, and interpolated 5th, 50th and 95th percentiles.
Bins with fewer than eight samples keep their count and have empty
statistics. The plot displays a deterministic subset of the scatter
samples. Statistics use the full set of valid samples.

Select **All samples**, **Rising edges** or **Falling edges**. Edge
direction is the sign of the centered difference of the aligned
reference, with dead band ±max(0.5 Hz, 0.001 times the nominal inner
deviation) per sample. Edge classification needs valid neighbors on
both sides. Flat or isolated samples still contribute to **All samples**.

Linear and quadratic least-squares models use all directions. The fit
uses the first half of the source interval. Validation uses the second
half after an eight-sample guard. A validation sample contributes to
RMS only if its reference value falls within the observed fit range
and a bin with at least eight fit samples. Unsupported validation
samples are counted separately. The GUI plots the observations and
bin statistics. The coefficients and fit support are available in the
export for analysis within the observed range.

## Dynamic response

Welch processing takes Hann-windowed sections from contiguous valid
runs at 48 kS/s with 50% overlap. Each run starts its own window grid.
IQ gaps and unknown symbols therefore cannot share a Welch window.
The reference and measured mean are removed individually per section.

For reference FFT `X` and measured FFT `Y`, the result uses

```text
Sxx = mean(X * conj(X))
Syy = mean(Y * conj(Y))
Syx = mean(Y * conj(X))
H   = Syx / Sxx
γ²  = |Syx|² / (Sxx * Syy)
```

All spectra share one-sided Hann power normalization. The exported
reference and measured PSD use Hz²/Hz, where the squared quantity
is FM deviation. The plots and CSV qualify bins using these defaults.

- At least four complete Welch windows. The default FFT length is
  512 samples.
- Reference PSD of at least the larger of −45 dB relative to the
  strongest non-DC reference bin and (10^{-8}) Hz²/Hz.
- Magnitude-squared coherence of at least 0.80.
- DC excluded.

Insufficient bins retain a quality code and leave H, phase and group
delay empty. Coherence is shown when the window count and reference PSD
qualify, including values below the threshold. Amber shading marks
excluded bins. Low coherence can arise from noise, nonlinear distortion
or changing alignment. A near-unity value supports the linear estimate
at that frequency under the measured conditions.

Phase is unwrapped within each continuous run of valid frequency
bins. Different runs have independent starting phases. Group delay
uses the centered derivative `-dφ/d(2πf)` and needs valid neighbors
on both sides. The M9 alignment delay removed before the comparisons
is reported separately in 48 kS/s samples. The plotted group delay
is relative to the aligned reference.

## Replay and export

```sh
python3 tests/test_fm_transfer_replay.py --fixtures build/m10-fixtures
build/m0-audit/cmake/dmr_replay --identify-transfer \
  build/m10-fixtures/dmr-intact/test.cf32 build/m10-fixtures/dmr-intact/symbols.csv \
  build/m10-result --reference rx-model --welch-size 512
```

The GUI **Export…** action uses the same schema as the CLI.

- `transfer_static.csv` contains bin statistics for the three directions.
- `transfer_scatter.csv` contains the displayed subset of measured
  reference/measurement pairs.
- `transfer_dynamic.csv` contains the PSD, bin quality, coherence,
  gain, phase and residual group delay.
- `transfer_metadata.json` contains version, IQ and reference
  provenance, sample interval, alignment delay, settings, model
  coefficients, fit-bin populations and fit/validation RMS. Unavailable
  numbers use JSON `null` or empty CSV cells.

## Verification and desktop acceptance

```sh
ctest --test-dir build/m0-audit/cmake --output-on-failure -R fm_transfer
```

The static fixtures verify a one-sided clipped plateau in all three
directions, a known quadratic polynomial, a separate held-out fit,
and exclusion of validation values beyond fit support. The dynamic
fixtures check a known FIR response within ±0.5 dB and ±5° after a
known alignment delay and achieve coherence above 0.99 in the
noiseless excited bins. Nonlinear mixed excitation and added noise
exercise the weak-reference and low-coherence masks. The IQ replay
verifies the export and reproduces all four files byte for byte
with identical input and settings.

For the desktop check, open the intact DMR IQ and symbol CSV in the
reference/residual dialog, then open **Transfer characteristic…**.
The intact Wide IQ fixture recovers gain 1.1401 and carrier offset
325.003 Hz. It provides 85 Welch windows and approximately +1.14 dB
in the well-excited FM baseband. The clipped fixture adds a plateau
near +1.325 kHz and raises the linear validation error to 352.7 Hz RMS.
Toggle the edge direction and check the shaded exclusions in the
dynamic view.

## DB0FDA comparison

The M4 30-second prefix was replayed again using its original
256 kS/s input, +96 kHz tuner offset, 12 kHz channel width, RRC 0.2
receive filter and 512-symbol level windows. The prefix SHA-256 and
the level-summary output match M4. The 2,241 qualified windows again
give a lower-level residual of +557.57 Hz relative to the upper
three-level fit and pair-center asymmetry of −282.13 Hz.

Compression of the negative peaks is one hypothesis suggested by
the lower-level residual. A flat lower static branch on both rising
and falling samples would support a memoryless compression model.
Separation by edge direction would instead motivate checking pulse
shape and other dynamic effects. The symbol cluster summaries from
M4 alone do not measure either time-aligned branch. A direct validation
still needs the actual DB0FDA TX sequence. The exploratory run below
uses the receiver decisions as a separate reference source.

### Receiver-decision experiment

The current DMR analyzer produced 143,894 timestamped decisions in
the first 30 seconds. Of these, 139,254 passed its decision margin.
Removing repeated clock indices left 139,250 usable hard decisions.
The extraction keeps uncertain symbols unknown and fits the symbol
clock from decision timestamps. It removes the known 50-sample RX
RRC delay and maps the 48 kS/s timestamps back to the original Raw IQ
clock. The estimated symbol-clock correction was −1.606 ppm. The
timing residual around that clock was 0.078 samples RMS at 48 kS/s.

The same three decision sequences were replayed with Wide and
12 kHz Narrow. Each 512-point Welch estimate qualified 28 consecutive
bins from 93.75 to 2,625 Hz. Their median coherence was about 0.99
in both paths.

| Recording interval | Valid samples, Wide | Welch windows | Wide linear validation RMS | Narrow linear validation RMS |
| --- | ---: | ---: | ---: | ---: |
| 0–10 s | 211,655 | 398 | 944.9 Hz | 326.2 Hz |
| 10–20 s | 221,643 | 419 | 815.4 Hz | 310.0 Hz |
| 20–30 s | 203,890 | 371 | 607.2 Hz | 294.5 Hz |

Measured Welch power above 3 kHz accounts for 9.7–22.7% of the
Wide total and 1.0–1.6% of the Narrow total. The large change in
wideband residual with the input tap, despite similar in-band
coherence, shows why a broadband error figure and the qualified
transfer bins are separate readouts. Sources of the out-of-band
component were not identified by the experiment. Coherence here
describes agreement with decisions derived from this recording.
It does not establish a transmitter-only response or verify the
decision sequence. These figures are also distinct from the M4
symbol-center RMS.

The [receiver-decision tools and workflow](dmr-decision-reference.md)
are available for further captures. The original DB0FDA experiment's
scripts, decision CSVs, replay and transfer exports are in
`build/m10-verification/db0fda-decisions/`. To view the second
interval, open the original DB0FDA IQ and
`decisions-narrow-10-20s.csv` in the reference/residual dialog.
The reference CSV and the exports explicitly label the source as
`receiver_decisions`.

## Linux replay load

CMake Release binaries replayed the same 60 s M2 Raw DMR recording at
1,024 kS/s and the 60.22 s M0 Channel IQ M17 recording at 48 kS/s.
Audio was disabled and ordinary event and spectrum outputs were
enabled. Each configuration ran three times on the same efficiency
core of an Intel Core i7-1255U.

| Profile | Mode | CPU seconds, median (min–max) |
| --- | --- | ---: |
| DMR | M9 baseline | 5.957 (5.953–5.958) |
| DMR | M10, transfer inactive | 5.920 (5.855–5.929) |
| M17 | M9 baseline | 0.923 (0.921–0.926) |
| M17 | M10, transfer inactive | 0.920 (0.917–0.926) |
| DMR | M10 analysis and export, 2 s Wide Raw fixture | 0.412 (0.409–0.413) |
| M17 | M10 analysis and export, 2 s Wide Raw fixture | 0.395 (0.392–0.396) |

The active times include M9 reconstruction, static and dynamic
estimation and CSV/JSON export. Ordinary replay showed no measurable
CPU increase in these trials. A paired M9/M10 run per protocol produced
byte-identical event and RF spectrum summaries. Local logs and the
benchmark harness are under `build/m10-verification/`.
