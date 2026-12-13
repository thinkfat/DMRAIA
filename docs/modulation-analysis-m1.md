# M1 · Symbol level statistics and affine fit

M1 extends DMR and M17 with unsmoothed statistics on the measured 4FSK
symbol decisions. The implementation and acceptance checks use plan 1.1
and the M0 checkout `498296e`. See the [M0 signal path and test baseline](modulation-analysis-baseline.md).

## Measurement

**View → Symbol level statistics…** opens a modeless window. It shows
frequencies relative to the receiver's tuned channel center. Plot centering
has no effect on these readings. The existing Measurements panel, symmetric
fit, plot markers, smoothing, timeslot and decoder output keep their
existing definitions. Pair-center asymmetry, for example, remains
`((μ[-1] − μ[-3]) − (μ[+3] − μ[+1])) / 2` in Hz, the midpoint of the
inner pair minus the midpoint of the outer pair.

Input is the same unnormalized frequency in Hz delivered to the existing
plots by DMR timing or by M17 sync tracking, after the selected RX pulse
filter or bypass. DMR uses its filtered and interpolated symbol sample
while timing is locked and the power gate is open. M17 measures gated
payload decisions after frame sync, in physical frequency order even for
inverted reception. M17's sync symbols are excluded. The detail window
pools available decisions from both DMR timeslots.

The initial symmetric fit and adaptive four-tone assignment use the same
algorithms as the existing plots. At each hop the detail window accumulates
the assigned symbols with Welford's method. A cluster with fewer than
nine decisions can cause the shared classifier to retain the last successful
partition for that window or fall back to the initial thresholds. If the
assignment is provisional, the displayed statistics derived from those
thresholds are also provisional. Cluster assignments are receiver
estimates.

| Reading | Calculation |
| --- | --- |
| Count, mean, standard deviation | Count and mean of the assigned Hz measurements. Sample standard deviation is `sqrt(M2/(n−1))` for `n ≥ 2`. |
| Spacing and spacing error | For adjacent tones `i,j`, spacing is `d = μ[j] − μ[i]`. Spacing error is `100 × (d / nominal_spacing − 1)`. The nominal spacing is 1296 Hz for DMR and 1600 Hz for M17. |
| Separation Q | `d / (σ[i] + σ[j])` when both sample standard deviations are available and their sum is positive. Q describes cluster separation. BER is measured elsewhere. |
| Affine offset and gain | Least squares of `μ[i] = b + g x[i] + e[i]`, one equal-weight point per selected cluster. The nominal frequencies `x` are `[-1944, -648, 648, 1944]` Hz for DMR and `[-2400, -800, 800, 2400]` Hz for M17. Gain is shown as `g`, `100 × (g − 1)` percent, and `20 log10(g)` dB for positive gain. |
| Residual and nonlinearity RMS | Signed residual `μ[i] − (b + g x[i])` for every measured level, including excluded levels. Nonlinearity RMS is `sqrt(sum(e[i]^2)/4)` when all four levels are present. The legacy RMS is computed across individual decisions. |

All four levels are selected by default. A valid selection needs at least
two measured levels. Fitting two points leaves zero residual degrees of
freedom, which the dialog reports. Residuals of excluded measured levels
are still informative in this case. Unavailable readings display a dash.
The default minimum count of 30 per cluster marks provisional values
with an asterisk. It is an indication of sample support and does not
change the assignment thresholds or the fit calculation.

The window holds 256, 512, 1024, 2048 or 4096 accepted decisions, advancing
by 64. Reset, closing/reopening, and changes of signal path such as RX
filter, gate or retune clear the accumulated window. Loss of measurement
lock or a gated break clears the preceding window. Normal sync intervals
in a locked M17 stream leave the window intact. Stored GUI preferences
are `gui/level_window_symbols`, `gui/level_minimum_count` and
`gui/level_fit_mask`. Work buffers are bounded, reused across windows
and allocated only when requested. Per decision the ring update is
constant time. The shared fit and accumulation run at hops, at most
75 per second of accepted symbols. The timing worker publishes immutable
summaries through the existing display snapshot, independently of plot
refresh. Closing the dialog disables the extra analysis.

## Offline JSONL export

```sh
build/dmr_replay capture.cf32 --protocol dmr --channel-rate 64000 \
  --events events.csv --level-stats levels.jsonl --level-fit-mask 14

build/dmr_replay capture-m17.cf32 --protocol m17 --channel-rate 48000 \
  --events m17-events.csv --level-stats m17-levels.jsonl \
  --level-window 512 --level-min-count 30
```

The decimal mask uses bits 0 through 3 in ascending frequency order;
15 selects all levels and 14 selects the upper three. JSONL schema 1
starts with a metadata record including the application version,
protocol, source path, input rate and format, RX filter, measurement
stage, timing/assignment method, gate, window, hop and fit settings. Raw
IQ replay also records the applied channel filter bandwidth and digital
tuning offset. The export accepts IQ file replay. Live RTL-SDR measurements
are available in the GUI.

Each following record is one complete window. The inclusive
`first_accepted_symbol` through `accepted_symbols` range is a one-based
ordinal over accepted decisions, with `segment` changing at breaks.
These ordinals do not establish sample-clock adjacency. Exact sample
position and timeslot remain `null` in this schema. The separate
[M2 history export](modulation-analysis-m2.md) uses time-based observations.
Absolute RF frequency, calibration, gain, source revision and
capture time are absent from this schema because this replay command
does not establish them. Each record contains counts, classification
and provisional flags, inclusion in the fit, gap and Q arrays in
ascending pair order, fit coefficients, signed residuals and nonlinearity
RMS. Invalid numeric fields are JSON `null`. Existing CSV and binary
exports keep their formats.

## Verification

- Direct statistics tests cover unequal populations, ideal levels, gain
  and offset, spacing, missing clusters, zero spread and degrees of
  freedom. The DB0FDA numerical fixture is `[-1921.4, -917.3, 624.7,
  2214.0]` Hz. Spacings are 1004.1, 1542.0 and 1589.3 Hz. Fitting the
  upper three yields gain about 1.2081 and a lower outer residual about
  +569 Hz. The fixture reproduces the screenshot arithmetic. The user
  has since identified a local DB0FDA IQ recording. The screenshot's
  interval within the recording remains unverified.
  [Capture details](modulation-analysis-status.md#db0fda-aufnahme-für-m4)
- The independent end-to-end generator uses an analytic, energy-normalized
  TX RRC pulse at 192 kS/s (α=0.2 for DMR and α=0.5 for M17),
  integrates instantaneous frequency to IQ phase, and samples the result
  at 64 or 48 kS/s. DMR uses seed 17 and a known BS sync sequence, and
  M17 uses existing conformance frames. The receiver uses its default
  RX filter in both cases. Every exported byte is identical with input
  blocks of 4096 and the repeating sequence 1/13/967/75. A separate
  run inserts 250 ms of zero IQ and verifies that no measurement window
  crosses the resulting segment boundary. Its two-level fit retains the
  excluded measured residuals in JSONL.
- With the ideal input, the gain bias of the test cascade is −0.59
  percentage points for DMR and −0.45 for M17. The bias was measured
  separately and left in the results below. Gain and offset targets
  are ≤1 percentage point and ≤10 Hz of the injected values.

| Protocol | Injected gain | Injected offset (Hz) | Median gain | Median offset (Hz) | Windows |
| --- | ---: | ---: | ---: | ---: | ---: |
| DMR | 1 | 0 | 0.994128 | 0.101 | 49 |
| DMR | 0.8 | +1000 | 0.795302 | 1000.081 | 49 |
| DMR | 1.2 | −1000 | 1.192954 | −999.879 | 49 |
| M17 | 1 | 0 | 0.995492 | 1.707 | 51 |
| M17 | 0.8 | +1000 | 0.796394 | 1004.235 | 51 |
| M17 | 1.2 | −1000 | 1.194590 | −1000.822 | 51 |

The Qt offscreen regression exercises both protocols, opening the
dialog, populated readings, fit selection with excluded residuals,
the provisional count threshold, changing window size and resetting.
The user completed the desktop visual check and the check with physical
RTL-SDR hardware successfully. macOS was not tested.
The AppImage and macOS builds use CTest and pick up the new replay tests
through their existing workflows.

## Linux replay performance

CMake Release (GCC, x86-64, Intel Core i7-1255U). M0 at `498296e` was
rebuilt from a Git archive with the same compiler, build type, Qt and
pinned libm17 checkout. The M0 harness supplies the same files of 60 s
(DMR) and 60.22 s (M17), without the audio plugins. The CLI comparison
runs three trials per mode with spectrum export, rotating the order of
the modes. CPU time is user plus system seconds for the replay process.
A rate of 0.674 MS/s, the slowest measured active run, is about 14 times
the M17 source rate at 48 kS/s.

| Protocol | CLI mode | MS/s median [min–max] | CPU seconds median [min–max] |
| --- | --- | ---: | ---: |
| DMR | M0 | 1.188 [1.166–1.199] | 3.230 [3.199–3.293] |
| DMR | M1 off | 1.173 [1.169–1.203] | 3.270 [3.190–3.282] |
| DMR | M1 export, 256 | 1.167 [1.101–1.171] | 3.288 [3.275–3.483] |
| DMR | M1 export, 4096 | 0.802 [0.776–0.816] | 4.780 [4.705–4.939] |
| M17 | M0 | 4.302 [4.176–4.332] | 0.671 [0.667–0.691] |
| M17 | M1 off | 4.202 [3.944–4.202] | 0.687 [0.687–0.729] |
| M17 | M1 export, 256 | 3.032 [2.930–3.113] | 0.953 [0.928–0.982] |
| M17 | M1 export, 4096 | 0.751 [0.674–0.756] | 3.844 [3.810–4.289] |

With the new analysis off, median CLI CPU time increased by 1.2% for
DMR and 2.4% for M17. Median CLI peak RSS was 19,420 KiB in each mode.
Events, spectrum CSV, spectrum readings and waterfall were byte-identical
to M0 with M1 off and with both measured window sizes. RSS measurements
cover the fixed replay interval.

For the CLI comparison, generate the input pair with
`python3 tools/m0_replay_baseline.py prepare <fixtures>`. Time
`dmr_replay <fixture> --protocol <dmr|m17> --channel-rate <64000|48000>
--events <events.csv> --spectrum <directory>` with
`DMR_AUDIO_DECODER_DIR="" LC_ALL=C /usr/bin/time -v`. Use the M0 binary
and the current binary without extra options and repeat with
`--level-stats <levels.jsonl> --level-window <256|4096>`. Throughput is the
input file size divided by 8 bytes per IQ pair and elapsed seconds.
The paired CLI measurements are stored locally in
`build/m1-verification/cli-performance.jsonl`.

For the GUI comparison, leave the detail dialog closed and run the
existing Linux harness in the same offscreen mode as M0:

```sh
python3 tools/m0_replay_baseline.py measure build/m0-audit/cmake \
  build/m0-audit/fixtures build/m1-verification/gui-performance --repeats 3
```

Thread CPU is expressed as a percentage of one logical core. The DSP
subtotal adds RF, channel, timing, voice and plots where present.
The measurements compare medians of three runs and report the full
observed range.

| Protocol | Build | Timing CPU % | DSP subtotal % | GUI thread CPU % | Peak RSS KiB |
| --- | --- | ---: | ---: | ---: | ---: |
| DMR | M0 | 6.20 [5.00–6.45] | 13.88 [11.16–14.27] | 10.95 [8.43–11.11] | 56,940 [56,876–56,992] |
| DMR | M1, dialog closed | 5.14 [4.84–5.38] | 11.64 [11.20–11.92] | 8.12 [7.67–8.34] | 56,900 [56,868–56,944] |
| M17 | M0 | 0.75 [0.71–0.80] | 5.93 [5.56–6.54] | 11.05 [9.94–12.41] | 56,732 [56,724–57,088] |
| M17 | M1, dialog closed | 0.73 [0.73–0.73] | 5.59 [5.53–5.68] | 8.62 [8.58–9.16] | 57,092 [56,784–57,428] |

All six M1 GUI runs completed at source pace (DMR 60.06–60.08 s and
M17 60.25–60.30 s). The comparison with the earlier M0 runs shows no
increase in median DSP CPU with the feature off under these conditions.
Run-to-run variability and CPU frequency scaling limit the precision
of the comparison. The raw M1 thread results are in
`build/m1-verification/gui-performance.jsonl`. Active-mode CPU and
throughput above are CLI measurements including JSONL export. The
physical RTL-SDR check has no recorded overrun or desktop CPU measurements.
