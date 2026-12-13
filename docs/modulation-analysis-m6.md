# M6 FM oscilloscope and square-wave measurements

Open **FM Analysis** beside **DMR Analysis** or **M17 Analysis**. The
source, tuning, capture and replay controls are shared. FM acquisition
uses the gated 48 kS/s discriminator samples from [M5](modulation-analysis-m5.md).
It runs independently of protocol sync and of the decoder pulse filter.
**FM input…** opens the existing Narrow/Wide and gate settings. Use Wide for
square-wave measurements when the source provides it and adjacent signals
permit it. For Channel IQ, the graph uses the signal passed through the
recording's channel filter.

## Acquisition and display

- The display has ten horizontal and eight vertical divisions. Timebase
  ranges from 50 µs/div to 1 s/div, which corresponds to 25 through 480,001
  samples including both endpoints. Vertical scale is adjustable in Hz/div.
  The horizontal axis shows seconds relative to the trigger marker, or to
  the start of a free-running trace.
- Auto offset sets the deviation reference to the complete trace mean.
  Manual offset uses the entered frequency relative to channel center. DC
  coupling shows the original discriminator values and centers the grid on
  the selected reference. AC coupling subtracts the complete trace mean for
  display and centers the grid at zero. Coupling affects neither the stored
  samples nor the trigger, and the deviation readouts keep their selected
  reference. **Reconstruction** selects **Linear** (the default) or
  **Sinc** for the plot. Sinc uses an eight-tap Lanczos-windowed kernel
  at quarter-sample intervals and extends the endpoint values at the
  edges. Both modes preserve peaks when the plot reduces sample density.
  Sinc can show intersample excursions and ringing. The setting affects
  only the display, including a held Single trace. Triggering, averaging
  and numerical measurements use the same samples as in Linear mode.
- **Rising** and **Falling** detect a crossing of the selected threshold in
  raw discriminator Hz. The preceding signal must reach the arming level
  one half of the set hysteresis away from the threshold, on the appropriate
  side. The selected pretrigger fraction determines how much time is shown
  before the crossing. Holdoff is in sample time from the previous trigger.
  The scope finishes the current trace before accepting another trigger.
- **Free Run** captures consecutive windows. With an edge trigger,
  **Continuous** falls back to a free-running trace after waiting in-gate
  for the longer of 250 ms and one trace duration. **Normal**
  waits for an edge and holds the last complete trace while waiting.
  **Single** captures one complete trace and holds it. **Arm / Reset**
  clears the plot, restarts acquisition, and rearms Single. A settings
  change affecting acquisition or a new source interval such as a replay
  seek also resets the capture. A gated gap discards incomplete data and
  resets averaging. A completed Single trace stays held across a gated gap.
- Trigger averages are available for edge-triggered Continuous and Normal.
  The scope interpolates each threshold crossing and aligns traces to that
  fractional sample position before taking the arithmetic mean. The
  displayed count accumulates up to the configured count and then begins
  a new batch. Free-running traces and Single captures use one trace.
- Scope controls are saved in the INI file under `gui/fm_scope/`. Leaving
  the tab releases scope acquisition. The M5 dialog can continue its own
  window measurements if it is open. The scope reads the existing FM tap
  and runs trace measurements in the plot worker. Decoder data paths are
  unchanged.

## Measurements

All values refer to the displayed complete trace before plot reduction.
An averaged trace is measured after alignment and averaging. The positive
and negative deviation entries are the trace maximum and minimum minus
the selected reference. Peak-to-peak is maximum minus minimum. DC mean is
the arithmetic mean relative to channel center. AC RMS is the RMS after
subtracting that mean.

Frequency is the reciprocal of the median period between interpolated
same-direction midpoint crossings. The midpoint is halfway between the
trace extremes, with a 10% step arming margin on either side. At least
three alternating crossings are needed and the observed period spread
must be within 5% of the median. CW, isolated edges and traces too short
to contain a period show an unavailable frequency.

Each complete half-period uses its **middle 40%**, between 30% and 70%
of the time separating opposite edges. High and low are the medians of
the corresponding half-period means. The central range and the departure
of each mean from its group's median must both stay within 8% of the
high-to-low step. Curves with insufficient plateau samples or unsuitable
shape leave the rectangle fields blank.

- Rise and fall use interpolated 10% and 90% crossings relative to the
  neighboring plateau means. Rising and falling edges are summarized
  separately by their medians.
- Overshoot and undershoot are the extreme excursion beyond the new
  plateau after the 90% crossing, as a percentage of the plateau step.
  The search excludes the final 10% of the half-period before the next
  transition. Values are the medians over the qualifying edges.
- Settling time runs from the 10% crossing to the first sample after
  which all remaining samples stay within ±2% of the step around the
  new plateau until 90% of the half-period. At least another 10% of
  the half-period must remain inside that band. Each direction is
  summarized by the median of edges with an observed settling interval.
- Plateau slope is a least-squares fit over the central interval.
  Droop is the signed change of that fit across the same samples.
  The table reports separate high and low medians.

The M5 bandwidth check uses the expected deviation, the measured
excursion and the highest relevant modulation frequency set in
**FM input…**. Include the relevant harmonics for an edge measurement.
When the required range exceeds the usable passband, the graph stays
visible with a warning and its numerical readings are suppressed. An
unknown source bandwidth is flagged. The passband affects rise, fall
and overshoot even when this planning check passes. To reproduce an
offline analysis, the existing M5 FM export contains the raw Float32
discriminator data and valid-interval CSV.

## Verification and desktop acceptance

Run the baseband, Wide IQ and Qt replay tests in the existing build.

```sh
ctest --test-dir build/m0-audit/cmake --output-on-failure -R 'fm_scope'
```

The noiseless baseband fixtures cover sine and 100 Hz square with known
offsets and deviation, delayed exponential edges, 10% over-/undershoot,
and 20 kHz/s plateau slopes. Required tolerances are 1% for amplitude,
the greater of two samples or 2% for timing, and 0.1% for frequency.
The acquisition test also checks pretrigger alignment, holdoff, the
250 ms fallback, Single hold through a gap, ten seconds of history and
reduction preserving isolated extrema. The Qt test plays Raw IQ through
Wide and checks the graph, marker, coupling, Single hold, reset and
Normal waiting for an unreachable threshold.

For a manual Linux desktop check, generate the same fixture in an
existing build directory and start the analyzer.

```sh
python3 -c 'from pathlib import Path; import runpy; runpy.run_path("tests/test_fm_replay.py")["scope_iq"](Path("build/m6-square.cf32"))'
build/m0-audit/cmake/dmr_analyzer build/m6-square.cf32
```

Open **FM Analysis**, select **Wide** in **FM input…**, set **10 ms/div**,
**Rising**, **Single**, and **425 Hz** threshold. Use the Reception
controls to restart the short replay if it has ended. The first interval
should show about 100 Hz with plateaus near +1425 and −575 Hz. It is
followed by a gated gap and then plateaus near +1225 and −375 Hz. Single
holds the first capture until **Arm / Reset**. The amber line marks
trigger time. Change AC/DC or the vertical scale while held to check the
display transformation. To compare Linear and Sinc on one edge,
select **200 µs/div**, rearm, then switch **Reconstruction** while the
trace is held. The two simulated plateau heights are separate from the
actual transmitter test.

The direct Wide IQ fixture produced 100.0000 Hz, plateaus at +1425.00
and −575.00 Hz, 23.86 µs rise and fall, and 7.32% over- and undershoot
for an ideal square at the IQ input. The apparent ringing and edge time
include the receive/resampling response. They are the measurement
baseline for this fixture and receive path.

## Linux replay load

A CMake Release comparison used the 60 s M2 Raw DMR recording at
1,024 kS/s and the 60.22 s M0 Channel IQ M17 fixture at 48 kS/s.
Each configuration replayed once per protocol with audio disabled.
The two inputs used disjoint sets of four efficiency cores on the
same Intel Core i7-1255U. Thread CPU is a percentage of one logical
CPU. Active tests used Free Run at 10 ms/div.

| Profile | Mode | Wall time (s) | Channel worker CPU (%) | Plot worker CPU (%) |
| --- | --- | ---: | ---: | ---: |
| DMR | M5, FM off | 59.92 | 4.51 | 2.15 |
| DMR | M6, FM off | 60.02 | 3.65 | 1.78 |
| DMR | M6, Wide scope | 59.96 | 4.87 | 2.02 |
| M17 | M5, FM off | 60.23 | 2.21 | 2.06 |
| M17 | M6, FM off | 60.24 | 1.78 | 1.73 |
| M17 | M6, Narrow scope | 60.28 | 2.17 | 1.99 |

All runs kept up with the file input. The single runs show no higher
channel-worker load with the tab disabled. They give a throughput
check and an estimate of active load. Repeated trials would be needed
to estimate the inactive overhead precisely. Logs and the local
benchmark harness are under `build/m6-verification/`.
