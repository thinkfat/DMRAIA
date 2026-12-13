# M3 · Conditioned histogram and eye diagram

## Controls

Open **View → Symbol transition matrix…** while receiving or replaying
DMR or M17. Rows represent the previous level and columns the current
level, in frequency order −3, −1, +1, +3. **Matrix value** selects count,
mean in Hz, residual in Hz, or sample standard deviation in Hz.
The residual is the conditional mean minus the unconditional mean of
the current level in the same scope. Asterisks mark cells with fewer
than 30 observations. Hover over a cell to see its count.

**Previous symbol**, **Current symbol** and **Next symbol** select the
cohort shown in the eye and histogram. **Any** leaves that position
unrestricted. The matrix continues to report all transitions within the
selected timeslot scope, so it remains a reference for choosing filters.
DMR offers all timeslots (including unidentified slots), TS1 and TS2.
M17 uses its aggregate scope.

**Clear filters** returns to the full legacy plots. **Reset** starts a
new measurement with the current selectors. Changing a selector discards
the old measurement and its in-flight plot snapshots. Closing the dialog
restores the full plots and turns off the additional analysis. The matrix
value preference is saved. The selectors start at **Any** and all
timeslots when the application opens.

The conditioned histogram uses up to 512 recent matching decisions and
the eye uses up to the configured trace count. The dialog reports the
cumulative match count and how many recent decisions and complete traces
are retained. These counts can differ when a decision falls near a
file boundary or the cohort is larger than the plot buffers. A histogram
bar may also lie outside the configured frequency range.

**File → Jump in IQ replay…** starts the current file at the requested
position in seconds. The offset is converted to a complete source IQ
pair. A jump starts a new receiver, filter and measurement epoch, like
Stop/Start. The DSP sample clock restarts at the requested position.
During a live receive-filter change, the new cohort starts at the filter
boundary. Source, gate and live gain or bandwidth changes also reset the
cohort where applicable.

## Decision-time alignment

The legacy histogram draws the last 512 timing measurements. The
legacy eye draws overlapping traces from existing 480-sample blocks and
marks two symbol positions. These are the plots used with all selectors
at **Any** and all timeslots selected.

Conditioned plots use the M2 observations. The matrix and cohort
selection share the same confidence and adjacency rules. DMR slot labels
come from the existing voice worker's verified or tracked burst events.
The alignment delays observations by 1,400 samples so those events can
label earlier decisions on the same clock. M17 uses its frame-local
decision time and excludes transitions across its sync fields. A
specific neighbour requires an adjacent trusted decision at that
position. With **Any** at that position, a measurement may be counted
even if that neighbour is missing.

The conditioned eye samples the received 48 kS/s FM waveform at
`decision_time + k` for integer offsets `k = −10 … +10`, using linear
interpolation for a fractional DMR decision time. Its orange line marks
zero at the actual decision point. The time axis covers about
−0.208 to +0.208 ms. Frequency centering follows the existing plot
preference. Missing or nonfinite waveform samples prevent that trace
from being drawn. A bounded look-behind ring retains the actual waveform.
The timing or voice worker passes bounded trace and moment snapshots to
the existing plot worker, which builds the density image outside the UI
thread. Legacy measurements and decoder selection remain independent of
the cohort controls.

## Acceptance checks

- The core test compares all 500 previous/current/next and scope combinations
  scope with counts derived from M2 matrices, tensors and unconditional
  statistics. It also checks the waveform at the fractional decision,
  across input blocks, after a filter epoch change, and after rolling over
  the histogram, waveform and eye buffers.
- The Qt test compares matrix counts with the offline M2 JSON for both
  protocols. It exercises TS1 and TS2, metric changes, clearing selectors,
  Reset, a running RX-filter change, Stop/Start and a seek into a silent
  IQ segment. The raster check verifies the decision marker, removal of
  stale pixels on a new selection, and restoration of both full plots.
- The user confirmed that the desktop GUI checks passed in both live and
  replay modes. To repeat the visual check during replay, open the matrix
  and select some populated transitions. Verify
  that the axis labels, counts and orange decision line are legible, that
  changing filters immediately clears stale traces, and that **Clear
  filters** restores the full display. Change the RX filter and jump to
  another file position while the dialog is open, then verify that the
  counts restart and the rest of the window remains responsive.

## Linux replay performance

CMake Release on the same Intel Core i7-1255U used for M0. The comparison
used the M0 offscreen GUI harness and the same 60 s DMR and 60.22 s M17
channel-IQ files. Each row is one run. The active runs opened the
transition matrix and selected current level +3, with the other
selectors at **Any** and all timeslots. The default eye limit was 200
traces. Audio decoding was disabled in all runs.

| Profile | Mode | Wall time (s) | DSP subtotal (% of one core) | Plot worker (%) | GUI thread (%) | Peak RSS (KiB) |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| DMR | M0 | 59.99 | 10.88 | 1.83 | 7.65 | 56,596 |
| DMR | M3 off | 60.01 | 10.68 | 1.87 | 7.78 | 57,092 |
| DMR | M3 active | 60.06 | 14.15 | 4.35 | 7.91 | 62,120 |
| M17 | M0 | 60.24 | 4.90 | 1.93 | 9.15 | 56,796 |
| M17 | M3 off | 60.23 | 5.06 | 1.96 | 8.73 | 56,832 |
| M17 | M3 active | 60.20 | 8.49 | 4.95 | 9.52 | 60,752 |

The DSP subtotal adds RF, channel, timing, voice and plots where present.
All runs kept up with the file rate. In the sampled active snapshots, the
match totals continued to grow while each histogram and eye held at most
512 decisions and 200 traces. The disabled change was within one
percentage point of M0 in the measured runs. The active plot worker
renders both rasters so the legacy views are available immediately when
filters are cleared.

The input pair is produced by
`python3 tools/m0_replay_baseline.py prepare <fixtures>`. The existing
`measure_gui` helper samples the GUI process's thread times from Linux
procfs. The local harness source, driver and results are in
`build/m3-verification/cohort-offscreen.cpp`,
`build/m3-verification/perf-gui.py` and
`build/m3-verification/performance.jsonl`. An additional replay of the
first eight seconds of the M2 physical CU8 capture at 438.3125 MHz and
1,024 kS/s took 8.01 s. The last logged GUI update showed 9,015 matches,
512 histogram decisions and 200 eye traces. Its local log is in
`build/m3-verification/raw-smoke/run/gui.log`. The user confirmed live GUI
acceptance. No separate live overrun measurements were recorded for M3.
The macOS check remains deferred.
