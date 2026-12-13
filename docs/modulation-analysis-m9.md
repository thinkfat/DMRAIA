# M9 FM reference reconstruction and residual analysis

Open **View → FM reference and residual…**, select the recorded IQ and
its TX symbol CSV, then choose **Analyze IQ**. The worker runs separately
from reception and supports cancellation. Drag the time slider or
change the visible interval to inspect waveform alignment and masked
regions. **Export…** writes the measured traces and numerical results.

Use a known TX symbol sequence for a measurement of transmitter errors.
For a diagnostic run, a symbol CSV built from the same receiver's
decisions can declare `symbol_source=receiver_decisions`. The GUI
and exports identify this provenance. Such an analysis exercises the
alignment and comparison, with a reference dependent on the recording.

## Reference profiles

| Profile | Symbol rate | Inner / outer deviation | TX pulse model |
| --- | ---: | ---: | --- |
| DMR | 4,800 symbols/s | ±648 / ±1,944 Hz | RRC α = 0.2, ten-symbol span |
| M17 | 4,800 symbols/s | ±800 / ±2,400 Hz | RRC α = 0.5, eight-symbol span |

DMR deviations and TX spectral edges come from clauses 10.2.2.1
through 10.2.2.3. The finite-span implementation follows the analytical
M4 reference generator. The 1,920 and 2,880 Hz pulse edges at
4,800 symbols/s give α = 0.2. [ETSI TS 102 361-1 V2.6.1](https://www.etsi.org/deliver/etsi_ts/102300_102399/10236101/02.06.01_60/ts_10236101v020601p.pdf#page=113)

M17's physical-layer specification establishes the deviation index
and RRC α = 0.5 with at least eight symbols of support. The local
M17 WAV generator supplies the matching finite-span convention. Both
profiles use unit pulse energy at ten samples per symbol, scaled to
the nominal inner deviation. [M17 Protocol Specification, Physical Layer](https://m17project.org/wp-content/uploads/2025/11/M17_spec.pdf#page=13)

## TX symbol file and replay

The CSV has configuration lines followed by indexed, signed TX levels.
The four allowed levels are −3, −1, +1 and +3. A missing index, `?`
or zero marks an untrusted or unknown symbol. `first_symbol_iq_pair`
is the expected center of TX symbol index zero, in pairs from the
beginning of the IQ file. It can be fractional. `symbol_clock_ppm`
adjusts the nominal symbol rate using a declared clock calibration.

```text
# fm_reference=1
# protocol=dmr
# format=raw-cf32
# input_rate=256000
# tuner_offset_hz=96000
# path=wide
# channel_bandwidth_hz=12000
# first_symbol_iq_pair=100
# symbol_clock_ppm=31
symbol_index,level
0,1
1,-3
2,?
3,3
```

The example shows the format. A complete analysis needs a longer
sequence and an IQ recording made from that sequence.

- Formats are `raw-cu8`, `raw-cf32`, and `channel-cf32`. Raw IQ
  requires the recorded tuner offset. Channel CF32 uses Narrow and is
  supported at 48 and 64 kS/s. A Channel IQ file already includes the
  recording's upstream RF response. To model the project's DDC, use the
  corresponding raw IQ.
- `first_iq_pair` and `iq_pairs` select an analysis interval of up to
  ten seconds. By default analysis starts at pair zero and reads up to
  ten seconds. Optional `rf_hz`, `rf_gain_db`, and `if_gain_db` record
  capture settings. `gate_dbfs` defaults to −75 dBFS.
- `model_carrier_hz` and `model_gain` let the operator supply known
  pre-DDC conditions for synthetic IQ. Their defaults are 0 Hz and
  unity gain. The calibrated Narrow tests use independently known
  values. Antenna and analog front-end effects, ADC quantization and
  the physical SDR response are outside this digital model.
- Delay is fitted in the range selected by `max_delay_samples`,
  default ±12 samples of the 48 kS/s FM stream. The fit estimates
  fractional delay at a fixed clock rate. For a known sample-clock
  error, supply `symbol_clock_ppm`.

The CLI runs the same offline worker code.

```sh
python3 tests/test_fm_residual_replay.py --fixtures build/m9-fixtures
build/m0-audit/cmake/dmr_replay --reference-residual \
  build/m9-fixtures/dmr/test.cf32 build/m9-fixtures/dmr/symbols.csv build/m9-result
```

## Validity and fit definitions

The nominal trace is the sampled shaped TX deviation. For the RX model,
the shaped TX deviation is independently integrated into complex IQ.
The generated IQ then passes through the same configured RawFrontend
DDC, FIR, phase discriminator and 64-to-48 kS/s resampler as the
capture. Both real FM comparisons use the existing pre-pulse-filter
tap. Modeled IQ at the input of the receiver carries the selected
offset and gain, so their effect on the complex RF filter is preserved.

The two comparisons use the same sample mask. The FM gate, finite
pulse support around unknown or absent symbols, DDC/filter settling
and the interpolation/search margin determine usable positions.
Excluded intervals are grey in the GUI. A failed gate excludes
measurement data. Uncertain TX symbols can leave visible measured
FM with the comparison and residual unavailable.

The aligned reference `x` uses eight-point fractional interpolation.
Positive delay means the recorded waveform arrives later than the
reference. For each candidate delay the worker minimizes the
mean-square error in `y - (b + g*x)` over the common valid samples.
The global offset `b` and positive gain `g` are the only amplitude
fit parameters. The fit requires at least 80 valid samples and a
positive correlation of at least 0.65. The nominal and RX-model
comparisons use independent fits on the same interval.

The three views show the uncorrected time-aligned nominal residual,
the affine nominal residual, and the affine RX-model residual.
The last gain is relative to the configured RX-model input gain.
Each normalized RMS uses the nominal inner deviation of the profile.
A noiseless reference that still shows a deviation is measuring
the remaining fit, finite-model and receive-path error.

`residual.csv` records 48 kS/s sample index, source time, both validity
flags, measured FM, aligned traces, predictions and the three residuals.
Invalid fields are empty. `metadata.json` records the source, reference,
profile, IQ interval, clock, FM path, fit parameters and RMS. Invalid
fits are JSON `null`. The output directory must be free of previous
residual export files.

## Verification and desktop acceptance

```sh
ctest --test-dir build/m0-audit/cmake --output-on-failure -R fm_residual
```

The direct 48 kS/s fixture tests a known 1.375-sample delay, −453 Hz
offset and 0.84 gain. Its intact synthetic trace has residual RMS
below 1 Hz. IQ fixtures use independent Simpson integration, 31 ppm
declared symbol-clock correction, a 0.43-sample delay, +325 Hz carrier
offset and 1.14 gain. They contain explicit unknown symbols and a
gated dropout. Results from the IQ replay are below.

| Protocol | Channel CF32 | Wide Raw CF32 | Narrow Raw, nominal fit | Narrow Raw, RX-model fit | Clipped Raw, RX-model fit |
| --- | ---: | ---: | ---: | ---: | ---: |
| DMR | 1.782 Hz | 0.864 Hz | 147.662 Hz | 0.282 Hz | 336.918 Hz |
| M17 | 2.453 Hz | 0.903 Hz | 308.823 Hz | 4.517 Hz | 465.461 Hz |

The intact IQ cases meet the 1% target with their respective inner
deviation references. The clipping fixtures use the same known
sequences and clip the positive TX deviation at 1 kHz. Their
residual survives the affine fit.

For the desktop check, open `test.cf32` and `symbols.csv` from the
generated DMR or M17 fixture directory. Use **RX-model comparison**
to check the measured and modeled traces, then switch to
**Uncorrected nominal comparison** to see the effect of carrier
offset and gain. Move the time slider into the masked intervals.
Repeat with a clipped fixture and confirm that the modeled residual
increases. The recordings are replay test vectors, independent of
live RF equipment.

## Linux replay load

Release binaries for M8 and M9 replayed the same 60 s M2 Raw DMR
recording at 1,024 kS/s and the 60.22 s M0 Channel IQ M17 recording at
48 kS/s. Each mode ran three times on the same efficiency core with
event and spectrum output enabled and audio disabled.

| Profile | Mode | CPU seconds, median (min–max) |
| --- | --- | ---: |
| DMR | M8 baseline | 5.452 (4.835–5.516) |
| DMR | M9, residual inactive | 5.624 (4.930–5.877) |
| M17 | M8 baseline | 0.889 (0.795–0.916) |
| M17 | M9, residual inactive | 0.909 (0.761–0.912) |
| DMR | M9 residual and CSV/JSON export, 2 s Wide Raw fixture | 0.682 (0.680–0.683) |
| M17 | M9 residual and CSV/JSON export, 2 s Wide Raw fixture | 0.663 (0.662–0.673) |

Median CPU differences with residual analysis inactive were +3.1% for
DMR and +2.3% for M17. The optional reconstruction is performed offline,
in a separate worker when invoked in the GUI. Local logs and the
benchmark harness are under `build/m9-verification/`.
