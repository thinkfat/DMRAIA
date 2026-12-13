# M2 · Symbol history statistics

## Observation and continuity

`SymbolObservation` is produced at the existing receiver decision point
on the filtered (or bypassed) 48 kS/s FM stream. It carries the integer
sample index and fractional position, symbol ordinal, segment, measured Hz,
protocol, slot where available, and level and confidence. The sample clock
includes the normal DSP delays summarized in the [M0 signal path](modulation-analysis-baseline.md).

| Protocol | Decision and level assignment | Boundaries |
| --- | --- | --- |
| DMR | Existing timing interpolation gives the decision coordinate and Hz. The latest accepted sync fit supplies center and deviation for the four-level assignment. The ordinal is the absolute ten-sample timing-frame index. | A gate or measurement lock break, sync reacquisition/rescue, or phase jump greater than three samples starts a new clock segment. Reported burst boundaries also separate cohorts. |
| M17 | The integer payload decision index and ordinal within the frame come from the receiver. Its tracked sync center and absolute scale give the levels in RF frequency order, including for inverted reception. | Each payload starts a separate segment. Gated decisions also break it. The eight omitted sync decisions prevent a transition between payloads. |

DMR replay delays observations by 1,400 samples (29.2 ms). Existing
decoder events arrive at the last of the 132 burst decisions, which
extend from 54 before to 77 after the reported sync reference (the
center-field position for a burst without its own sync). Measurements
inside that burst inherit the reported TS1 or TS2. Regions outside
reported bursts, unknown-slot events and conflicts enter the aggregate
only. The adjacent CACH or guard interval is outside the burst range.
This association is independent of audio or slot selection.

Measured values within 0.85 fitted steps of their assigned level are
admitted as hard decisions. Values outside that range, nonfinite values,
and tentative M17 stream acquisition are uncertain and separate
histories. M17's tentative payload stays uncertain even if the decoder
later accepts the frame. The observation type also
distinguishes known and corrected labels. Replay reports hard decisions
and uncertain measurements on this timing path. The unit tests provide
known labels for the direct-symbol models.

Adjacent observations must agree in protocol, segment and slot, advance
the ordinal by one, and be 7–13 samples apart. The timing check allows
tracking drift around the ten-sample symbol period while rejecting jumps.
Reset clears the counts, moments and previous decisions. The core retains
two previous observations and fixed-size moments in each scope. Timing
outputs reuse per-block storage and the DMR delay buffer is bounded.

## Replay export

```sh
build/dmr_replay capture.cf32 --protocol dmr --channel-rate 64000 \
  --events events.csv --symbol-history history.json

build/dmr_replay capture-m17.cf32 --protocol m17 --channel-rate 48000 \
  --events m17-events.csv --symbol-history m17-history.json
```

JSON schema 1 contains an aggregate scope and, for DMR, TS1 and TS2.
It records the source and filter settings, first and last observed
coordinates, confidence counts and valid-chain counts. The array position
corresponds to level order −3, −1, +1, +3 on each axis.

| Field | Axes and observations |
| --- | --- |
| `unconditional` | Current level. Includes all trusted measurements, even isolated ones. |
| `matrix` | Previous level, current level. The value comes from the current decision. |
| `tensor` | Previous, current, next. The value comes from the middle decision when its successor is received. |

Each cell gives the count, mean Hz, sample standard deviation in Hz
using `n−1`, mean minus nominal Hz, and mean minus the unconditional
mean of that same current level and scope. Empty statistics and a
standard deviation with fewer than two observations are JSON `null`.
Residuals include receiver frequency error and the configured filter
response. Conditional differences can arise from the normal pulse
response, sample timing, classification or signal impairment. The
summary does not identify a physical cause on its own.

The M1 level export retains its format. The M2 summary covers the
whole offline replay. The existing Eye and Histogram views retain their
unconditioned view.

## Verification

The Qt offscreen regression passed, and the user confirmed that the
desktop GUI visual check passed.

- Exact unit sequences exercise known labels, matrix/tensor counts,
  an omitted ordinal, uncertain labels, an independently shifted sample
  time, segment breaks, a slot switch on a continuous clock, reset,
  and delayed DMR slot labels on both sides of a block boundary.
- The direct-symbol models use all combinations for DMR and M17.
  Static `max(−1920, 1.2 x)` gives zero conditional difference from
  the unconditional mean of a given symbol. The memory model
  `0.8 x[n] + 0.2 x[n−1]` matches its cell means and theoretical
  differences within 0.01 Hz.
- The native DMR test checks that each observation addresses the actual
  interpolation point, including after a partial block.
- The offline fixtures use the independent TX-RRC IQ generator from M1,
  ideal amplitude, no added noise or carrier offset, DMR seed 37 with
  alternating explicit TS1/TS2 sync, and M17 conformance frames. A
  second run inserts 250 ms of zero IQ between copies. JSON and decoder
  event CSV are byte-identical across block sizes 4,096, 262,144 and the
  repeating 1/13/967/75 pattern. The event CSV also matches replay
  without the M2 option. M17's valid counts double across the inserted
  gap without adding cross-gap pairs or triples. Conjugated M17 IQ mirrors
  the levels and conditional means on the frequency axis.

| Profile | Trusted decisions | Pairs | Triples | Largest matrix conditional residual (Hz) | Largest tensor conditional residual (Hz) |
| --- | ---: | ---: | ---: | ---: | ---: |
| DMR | 4,516 | 4,452 | 4,388 | 9.6959 | 36.1604 |
| M17 | 3,496 | 3,477 | 3,458 | 83.0313 | 151.6340 |

The conditional residuals are relative to the unconditional mean of the
current level, using cells with at least 30 observations. These reference
values include normal pulse response, filter truncation and the receiver's
timing. DMR counts for TS1 are 2,022 / 2,006 / 1,990 and for TS2 are
2,112 / 2,096 / 2,080 (decisions, pairs, triples). M17 has 19 independent
payloads of 184 decisions each, with 183 pairs and 182 triples per payload.

## Linux replay performance

CMake Release, GCC, Intel Core i7-1255U. Each mode ran three times
against the M0 channel-IQ fixtures (60 s DMR and 60.22 s M17), with
spectrum and event exports enabled and audio disabled. The order of
the four modes was rotated between trials. M0 and M1 were rebuilt
from their tagged or committed sources with the same compiler and
pinned libm17 checkout.

| Protocol | CLI mode | MS/s median [min–max] | CPU seconds median [min–max] |
| --- | --- | ---: | ---: |
| DMR | M0 | 3.901 [3.881–3.914] | 0.982 [0.979–0.986] |
| DMR | M1 | 3.892 [3.885–3.917] | 0.983 [0.979–0.986] |
| DMR | M2 off | 3.936 [3.912–3.990] | 0.974 [0.960–0.980] |
| DMR | M2 active | 3.896 [3.869–3.907] | 0.985 [0.981–0.991] |
| M17 | M0 | 13.438 [13.345–13.780] | 0.214 [0.208–0.215] |
| M17 | M1 | 13.665 [13.434–13.717] | 0.211 [0.209–0.215] |
| M17 | M2 off | 13.436 [13.133–13.658] | 0.215 [0.211–0.220] |
| M17 | M2 active | 13.094 [12.921–13.742] | 0.220 [0.210–0.223] |

Median peak RSS was 19,564 KiB in each mode. With the new analysis off,
the median CPU changes relative to M0 were −0.77% for DMR and +0.24%
for M17. With it active, the slowest observed rates were 3.869 MS/s
and 12.921 MS/s respectively. Event CSV, spectrum CSV, spectrum readings
and waterfall were byte-identical across modes in the checked trial.

To reproduce, prepare the inputs with
`python3 tools/m0_replay_baseline.py prepare <fixtures>`. Time
`dmr_replay <fixture> --protocol <dmr|m17> --channel-rate <64000|48000>
--events <events.csv> --spectrum <directory>` with
`DMR_AUDIO_DECODER_DIR="" LC_ALL=C /usr/bin/time -v` three times for
each binary. Repeat with the current binary and
`--symbol-history <history.json>` for the active measurement. Throughput
is input file size divided by eight bytes per IQ pair and elapsed seconds.
The paired results are in `build/m2-verification/cli-performance-final.jsonl`.
These are offline measurements. The user deferred macOS testing.

## Physical RTL-SDR check

On 13 December 2026 the Linux CLI received through a Generic RTL2832U OEM
with an Elonics E4000 tuner. Both 60-second CU8 captures used a 12 kHz
channel bandwidth, +1 ppm correction and 21 dB applied IF gain. The
driver's 524,288-pair USB ring peaked at 8,192 pairs in both runs. The
driver reported zero dropped pairs and both commands exited with code 0.

| Channel | Sample rate | Captured IQ pairs | Accepted DMR timing syncs | Decoder slot events |
| --- | ---: | ---: | ---: | ---: |
| 438.500 MHz | 256 kS/s | 15,360,000 | 0 | 0 |
| 438.3125 MHz | 1,024 kS/s | 61,440,000 | 1,249 | 1,817 |

The history export ran offline on the physical capture. At 438.3125 MHz
it admitted 281,613 hard decisions and excluded 6,281 uncertain decisions.

| Scope | Decisions | Pairs | Triples |
| --- | ---: | ---: | ---: |
| All | 281,613 | 272,973 | 264,913 |
| TS1 | 108,315 | 105,727 | 103,285 |
| TS2 | 126,877 | 123,881 | 121,097 |

Replay event CSV matched the live CSV for both captures. For the DMR
capture with sync, the JSON and event CSV were byte-identical with
4,096-pair blocks and the repeating 511/8,191/997/16,384 block pattern.
The capture without sync produced empty history scopes. Physical M17
reception remains untested because no M17 signal source was available.

To repeat the configured DMR capture and its history replay:

```sh
DMR_AUDIO_DECODER_DIR='' build/m0-audit/cmake/dmr_replay --rtl 0 \
  --protocol dmr --channel-hz 438312500 --raw-rate 1024000 \
  --tuner-offset 100000 --channel-bw 12000 --ppm 1 --gain-db 19 \
  --seconds 60 --events live-events.csv --record-iq live.cu8

build/m0-audit/cmake/dmr_replay live.cu8 --protocol dmr \
  --raw-format cu8 --raw-rate 1024000 --tuner-offset 100000 \
  --channel-bw 12000 --events replay-events.csv --symbol-history history.json
```

For the first run the channel was `438500000`, the input rate `256000`,
the tuner offset `96000` and the requested RF gain `21.5`. The captures,
sidecars, logs and exports are local under
`build/m2-verification/live-rtl.0JPR7C/` (438.500 MHz) and
`build/m2-verification/live-rtl.3GMtSo/` (438.3125 MHz).
