# M5 · Protocol-independent FM measurement

## Measurement paths

The paths run at 48 kS/s and measure frequency in Hz relative to the
tuned channel center. They use signal energy for gating and can measure
an unmodulated carrier or an FM test signal when there is no DMR or M17
sync. The GUI enables the branch while **View → FM measurements…** is
open. Closing the dialog releases its buffers. The optional CLI path is
enabled by `--fm-analysis`.

| Path | IQ source | FM stage |
| --- | --- | --- |
| Narrow | Raw frontend narrow output or centered Channel IQ | The existing `ChannelFrontend::fm48` discriminator and resampler before the decoder's RRC, RC or bypass selection. The matching linear IQ power comes from the same prefilter clock. |
| Wide | Existing Raw frontend wide output, or a synchronized centered `--wide-iq` companion in the CLI | A separate `ChannelFrontend` discriminator using the existing 64→48 kS/s resampler when applicable. It bypasses the decoder pulse filter. |
| Direct native 48 kS/s | Centered CF32 | FM uses the native clock and bypasses the IQ-to-FM resampling stage. The CLI accepts this profile with `--fm-only` without enabling any protocol decoder. |

The wide path uses the existing wide DDC branch and its fixed filter.
Narrow uses the existing receiver channel bandwidth. The FM dialog's
peak and modulation frequency parameters assess feasibility. The RF
spectrum still consumes the original complex IQ. Wide FM follows the
entire passband, so strong energy from another station in that band can
distort a measurement even when the energy gate is open.

## Gate, timing and buffers

The phase-difference discriminator reports instantaneous frequency.
The FM branch uses aligned prefilter IQ power, with a default gate of
−75 dBFS. The first 64 samples above the gate are reserved for settling
after opening, a reset or an invalid sample. A drop below the gate or
a nonfinite frequency or power ends the current valid interval and
clears the partial measurement window. Valid intervals use half-open
48 kS/s sample indexes and carry a segment number.

A completed window contains 4,800 contiguous valid samples (100 ms).
Mean frequency is the arithmetic mean. RMS deviation is the
population RMS after removing that mean, calculated with Welford's
algorithm. Low-frequency measurements depend on how much of a modulation
period the window covers. The dialog displays the latest complete
window in the current valid interval. At a loss of signal it clears
the last displayed numeric result. A GUI reset, path or gate change,
receiver retune, raw bandwidth or gain change, seek or restart
begins a fresh measurement. Changing the decoder's RX pulse filter
leaves the FM path running.

The optional measurement branch owns a 65,536-sample ring. The GUI
publishes a bounded numeric snapshot with the existing display update
and releases the samples it has consumed. The CLI drains the ring in
chunks of at most 4,096 samples. If a reader falls behind the ring's
capacity, unread data are discarded, counted and followed by a new
segment after settling. An upstream USB failure or overrun is reported
by the existing receiver. A new receiver run starts a new FM clock.

The CLI sample zero is on the output stage's 48 kS/s clock. The
metadata expresses its time relative to source IQ sample zero. For
native 48 kS/s it is half an IQ sample earlier. At 64 kS/s the
discriminator plus resampling origin is `(64/3 − 1/2)/64000` s. Raw
IQ also subtracts the DDC group delay, aligned between the narrow
and wide branches. Details are in the [M0 signal path](modulation-analysis-baseline.md).
The first accepted index is later because of the energy gate and
settling guard.

## Bandwidth and validity

For Raw IQ, the dialog reports the narrow nominal channel bandwidth or
the fixed wide nominal IQ bandwidth of 42 kHz. A conservative planning
half-range subtracts half the DDC transition parameter from the cutoff.
For a 12 kHz narrow channel that gives ±4.75 kHz. Wide gives ±19 kHz.
At 256 kS/s the actual wide DDC first reaches −1 dB at about 19.54 kHz,
and the 64→48 FM FIR prototype reaches −0.1 dB at around 19 kHz. The
planner limits baseband modulation frequency to below 18 kHz when using
this FM resampler, and below the 24 kHz Nyquist frequency at native
48 kS/s. These are planning limits. Measurement precision depends on the
signal and its position in the actual RF and FM filter responses.

The estimate uses the observed mean's distance from the channel center
plus the larger of measured peak and declared peak deviation, plus
the highest interested modulation frequency. This is the one-sided
Carson estimate around an offset carrier. The default expected peak
deviation and highest modulation frequency are 2,000 Hz and 1,000 Hz.
Bandwidth-limited windows retain their indexes and quality flags. They
have no numeric offset or RMS result.

An existing analyzer Channel IQ sidecar can supply the nominal DDC
bandwidth to the GUI. For a CLI Channel IQ replay, `--fm-input-bw HZ`
declares the usable full source bandwidth when known. In its absence
the RF bandwidth is reported as unknown, and the known FM processing
limits still apply. The actual recorded IQ bandwidth should be checked
before using results near the passband edge.

## Replay export

```sh
build/dmr_replay carrier.cf32 --channel-rate 48000 --fm-only \
  --fm-analysis fm-carrier --fm-peak-hz 0 --fm-modulation-hz 0

build/dmr_replay capture.cu8 --raw-format cu8 --raw-rate 256000 \
  --tuner-offset 96000 --protocol dmr --events events.csv \
  --fm-path wide --fm-analysis fm-wide
```

With `--fm-only` the command skips protocol decoding. Without it, normal
decoding and the existing exports stay enabled. The GUI supports physical
live reception through the same sources as before. CLI FM export is
available on file replay.

- `fm_hz.f32` contains the unmodified prefilter discriminator sequence
  as little-endian Float32 Hz. Index zero is the first record. Use the
  interval table to identify valid samples.
- `valid_intervals.csv` contains the half-open valid sample ranges and
  segment IDs. Modulation bandwidth qualification is recorded separately
  in `measurements.jsonl`.
- `measurements.jsonl` contains completed 100 ms windows with a bandwidth
  flag, mean frequency and AC RMS deviation. Invalid numeric fields
  are JSON `null`.
- `metadata.json` records the software version, source/format/rate,
  branch, DDC offset when known, sample-clock origin, bandwidth
  assumptions, gate, window and loss counters. The RF reference is
  the tuned channel center.

A replay jump starts a new FM measurement epoch. The separate continuous
file-position display remains tracked as a GUI feature.

## Verification

The user completed the GUI check successfully.

The CLI test generates IQ directly from the analytic phase integral.
It checks CW at 0, ±1,000 and ±2,500 Hz, independent of sync. The
phase-integral tests measure 100 Hz with 500 Hz peak and 1 kHz with
2,000 Hz peak. They use direct Channel IQ at 48 and 64 kS/s, plus
Raw IQ at 256,000 and 225,001 S/s. The thresholds are 1 Hz absolute
carrier error and 1% AC RMS error for the specified passband cases.
Replayed Raw IQ cases at both rates use the existing DDC in the
Narrow and Wide paths.

The gate/dropout test verifies sample positions, invalid startup and
settling, and separate segments on either side of the interruption.
The core test verifies reset and counts an intentional ring overflow.
A fragmented replay with the downstream RX filter switched to bypass
produces byte-identical M5 files. The offscreen Qt test verifies both
paths with synthetic IQ, energy gating, reset and the independent
decoder RX-filter control. The bandwidth test verifies that out-of-range
windows carry `null` numeric results.

| Raw input rate | Path | RMS at 100 Hz, 500 Hz peak | RMS at 1 kHz, 2,000 Hz peak |
| ---: | --- | ---: | ---: |
| 256,000 S/s | Narrow | 353.530 Hz | 1,413.556 Hz |
| 256,000 S/s | Wide | 353.554 Hz | 1,413.694 Hz |
| 225,001 S/s | Narrow | 353.530 Hz | 1,413.556 Hz |
| 225,001 S/s | Wide | 353.553 Hz | 1,413.652 Hz |
| Analytic target | | 353.553 Hz | 1,414.214 Hz |

These measured RMS results use the last valid window of the generated
fixtures. The injected −1,000 Hz carrier offset rounded to −1,000.000 Hz
in every listed raw case. The largest observed RMS difference shown is
0.658 Hz, about 0.047%. This characterizes the tested passband points.

## Linux replay performance

CMake Release on the Intel Core i7-1255U used for M0. Three rotating
trials per mode used the same files within each comparison, with normal
decoding, event export and RF spectrum enabled and audio disabled.
The DMR input was the 60 s M2 Raw CU8 recording at 1,024 kS/s. The M17
input was the 60.22 s M0 Channel IQ fixture at 48 kS/s. Active figures
include writing the FM files. CPU seconds combine user and system time.

| Profile | Mode | MS/s median [min–max] | CPU seconds median [min–max] |
| --- | --- | ---: | ---: |
| DMR | M0 | 24.363 [23.792–25.311] | 2.517 [2.396–2.579] |
| DMR | M4 | 24.337 [22.680–24.344] | 2.517 [2.512–2.706] |
| DMR | M5 off | 24.576 [23.830–24.822] | 2.497 [2.472–2.573] |
| DMR | Narrow | 25.044 [22.950–25.386] | 2.448 [2.413–2.664] |
| DMR | Wide | 21.451 [21.023–21.486] | 2.856 [2.852–2.916] |
| M17 | M0 | 6.517 [6.219–6.646] | 0.443 [0.425–0.463] |
| M17 | M4 | 6.690 [6.457–6.717] | 0.432 [0.430–0.447] |
| M17 | M5 off | 6.634 [6.587–6.663] | 0.435 [0.433–0.438] |
| M17 | Narrow | 5.820 [5.748–5.826] | 0.496 [0.496–0.502] |

With FM disabled, the median CPU change relative to M4 was −0.82% for
DMR and +0.83% for M17. M5 off, Narrow and Wide produced byte-identical
legacy event and spectrum outputs in the checked trial. Narrow in native
48 kS/s and the additional Wide discriminator both kept up with the
input rate with considerable headroom. The harness and raw timings are
under `build/m5-verification/`.

Two active offscreen GUI runs used the same recordings. The Wide DMR
run took 60.04 s with 5.76% channel-worker CPU, and the Narrow M17 run
took 60.28 s with 2.44%. The percentages are relative to one logical
core. Both ran at source pace and displayed FM measurements. The
raw thread timings are in `build/m5-verification/gui-performance.jsonl`.
These runs used file replay. Physical live-SDR and macOS verification
were not performed for M5.
