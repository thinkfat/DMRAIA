# DMR Air Interface Analyzer

A standalone C++17 analyzer for DMR and M17 4FSK on little-endian Linux and Apple Silicon macOS. The Qt 6 application, `dmr_analyzer`, provides live RTL-SDR reception and real-time IQ file replay with spectrum, waterfall, eye diagram, decision-level histogram, modulation measurements and protocol-specific reception status. The command-line tool, `dmr_replay`, processes the same inputs and exports events and analysis data. Both use the shared `dmr_core` library and support decoded audio through optional plugins.

## License

The project’s own source code is licensed under the GNU General Public
License, version 3 or any later version (`GPL-3.0-or-later`).
See [LICENSE](LICENSE) for the full text of version 3.

The imported DSD interleave table carries its own
[ISC license notice](tools/dmr_ambe_interleave.h). The reference recordings
are distributed with the permission described under
[Tests and reference data](#tests-and-reference-data).

## Build and run

Build with CMake 3.16 or later, a C compiler and a C++17 compiler. The CLI has no Qt dependency.
The default CMake build includes M17 and downloads the pinned libm17
source during configuration. The M17 replay tests require Python 3.
Use `-DDMR_BUILD_M17=OFF` for a DMR-only build.
For an existing build directory that cached `OFF`, reconfigure with
`-DDMR_BUILD_M17=ON`.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
build/dmr_replay --help
```

For the GUI, install Qt 6.2 or later with Widgets, Multimedia, OpenGL Widgets
and Linguist Tools, then enable the GUI target:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DDMR_BUILD_GUI=ON
cmake --build build -j
build/dmr_analyzer
```

The standalone GNU Make build supports DMR. Use `make -j test` for the CLI
and its tests, or `make -j gui` for the GUI. GNU Make uses pkg-config to
locate Qt. The executables are in `build-make/`. Live reception requires
`librtlsdr.so.0` or `librtlsdr.so.2`, which is loaded when accessing the
hardware. File replay works without it.

### Linux AppImage

The [Linux AppImage workflow](.github/workflows/appimage.yml) builds the
x86-64 GUI on Ubuntu 24.04 and bundles Qt with PulseAudio support and
`librtlsdr.so.2`. The AppImage ships without a voice decoder. It targets Ubuntu 24.04 and
comparably recent Linux distributions. Desktop audio uses PulseAudio or PipeWire's PulseAudio
interface. Live reception requires host USB permissions for the RTL-SDR device.

Run the workflow manually to download a test build from the Actions run.
Pushing a version tag such as `v1.1.0` creates or updates the GitHub Release
for that tag with the AppImage and its SHA-256 checksum. The AppImage
contains the analyzer's license and README under
`usr/share/doc/dmr-analyzer/`. Release filenames include the tag. A
manual branch build uses the first 12 characters of the commit hash. To
run the AppImage:

```sh
sha256sum --check DMR-Analyzer-v1.1.0-x86_64.AppImage.sha256
chmod +x DMR-Analyzer-v1.1.0-x86_64.AppImage
./DMR-Analyzer-v1.1.0-x86_64.AppImage
```

On systems without FUSE support, run it with `--appimage-extract-and-run`.

For a local AppImage build on Ubuntu 24.04, install the workflow
dependencies and run:

```sh
bash packaging/appimage/build.sh build-appimage dist v1.1.0
```

### macOS development builds

The [macOS workflow](.github/workflows/macos.yml) builds the CLI and Qt
analyzer on Apple Silicon. It runs the unit tests, IQ replay reference,
and RTL-SDR fixture tests. It uses Xcode, CMake, Homebrew's Qt 6 packages,
and Python with NumPy. Hardware reception and audio output can be tested
on a Mac with a connected receiver and audio device.

After a successful run, sign in to GitHub and download
**DMR-Analyzer-macOS-arm64** from the run's **Artifacts** section. Open the
downloaded ZIP and extract the enclosed `.tar.gz` to get the two
executables. The GUI development build uses Homebrew's Qt libraries and
runs from Terminal:

```sh
brew install qtbase qtmultimedia
cd DMR-Analyzer-macOS-arm64
./dmr_analyzer
```

The workflow also builds an Apple Silicon disk image containing the
DMR Analyzer application with Qt and the RTL-SDR libraries. Development
images appear under **Artifacts**. Pushing a version tag publishes
`DMR-Analyzer-<tag>-macOS-arm64.dmg` and its SHA-256 checksum on the
GitHub Release. The app uses an ad-hoc signature for these builds.

## IQ inputs and CLI replay

For FM measurements independent of protocol sync, open **FM Analysis**.
It displays the discriminator trace with adjustable timebase, edge trigger
and deviation and square-wave readouts. Use **FM input…** to select Narrow
or Wide, set the power gate and review the usable bandwidth. Narrow takes
the discriminator output before the decoder pulse filter. Wide uses the
existing wide IQ branch when available. **View → FM measurements…**
shows the mean offset and RMS deviation. Use `dmr_replay --fm-analysis DIR`
to export FM samples and their valid intervals.
The **Baseband spectrum** view adds the one-sided FM spectrum,
harmonic markers and THD. Replay can export the same measurements with
`--fm-spectrum`.
[Oscilloscope](docs/modulation-analysis-m6.md) ·
[Baseband spectrum and THD](docs/modulation-analysis-m7.md) ·
[FM path and bandwidth](docs/modulation-analysis-m5.md)

Open **Transfer Analysis** to capture a manual modulation frequency
response or input-level sweep. Set the external tone and voltage, capture
settled points, and save the complete sweep as JSON or CSV.
[Manual sweep and test signals](docs/modulation-analysis-m8.md)

For IQ recordings with a known TX symbol sequence, **View → FM
reference and residual…** aligns the FM trace with the nominal
waveform and the digital receiver model. Use
`dmr_replay --reference-residual IQ SYMBOLS.csv OUT_DIR` to export the
comparison offline. [Residual analysis and reference format](docs/modulation-analysis-m9.md)

From that comparison, **Transfer characteristic…** shows the static
FM deviation curve and a coherence-qualified Welch response.
Use `dmr_replay --identify-transfer IQ SYMBOLS.csv OUT_DIR` for offline
export. [Transfer analysis and quality criteria](docs/modulation-analysis-m10.md)

For exploratory analysis of Raw DMR IQ, the developer tools can prepare
a symbol reference from the receiver's hard decisions.
[Extract and prepare receiver-decision references](docs/dmr-decision-reference.md)

### Generate synthetic M17 test IQ

The standalone fixture generator takes a speech WAV and produces a synthetic
M17 voice transmission at 48 kS/s. It needs Python 3.10 or later, NumPy,
SciPy, and a shared [Codec 2](https://github.com/drowe67/codec2) library with
3200-bit/s encoding. Use `--codec2-library PATH` if the library is outside
the system loader's search path.

```sh
python3 tools/m17_wav_to_iq.py speech.wav m17-clean.cf32 \
    --source N0CALL --destination '@ALL'
python3 tools/m17_wav_to_iq.py speech.wav m17-noisy.cf32 \
    --source N0CALL --offset-hz 350 --noise-dbfs -50 --seed 17
```

The output is headerless little-endian complex float32 (interleaved I/Q).
Its `.txt` sidecar records the sample rate, generator options, expected
link setup frame, stream frame count and hashes. Noise power is in dBFS
relative to unit complex magnitude. The default carrier amplitude is 0.5
and each end has 50 ms of idle samples. Use the same input and dependency
versions to reproduce a fixture byte for byte.

For a mono WAV containing an existing M17 discriminator signal, use
`--mode baseband --hz-per-full-scale HZ` to set the deviation represented
by a normalized sample value of 1. The generator resamples the waveform
and applies FM directly. Use the M17 CLI receiver below to replay either
kind of fixture.

Run the generator tests from the repository root with
`python3 -m unittest discover -s tests -p test_m17_wav_to_iq.py`.
The symbol checks use reference digests from
[m17-conformance v0.1.0](https://github.com/M17-Project/m17-conformance/releases/tag/v0.1.0).

### Receive M17 in the CLI

The CMake build includes the M17 receiver by default. Select it with
`--protocol m17`.

```sh
cmake -S . -B build
cmake --build build --target dmr_replay
build/dmr_replay m17-clean.cf32 --protocol m17 --channel-rate 48000 \
    --events m17-events.csv
```

For centered Channel IQ, select 48000 or 64000 samples per second.
The default is 64000. Raw IQ and RTL-SDR use the existing channel
front end. M17 defaults to an RRC receive filter with a roll-off of
0.5. Use `--rx-filter bypass` to compare with unfiltered demodulation.

The CSV records the first synchronization symbol on the 48 kS/s clock,
the estimated discriminator offset, the sync correlation, and polarity.
Each Link Setup Frame carries a CRC status. Rows with a valid CRC also
include source and destination callsigns, TYPE, and the full LSF in hex.
The `frame` column identifies a directly received LSF (`lsf`) or one
reconstructed from the stream's Link Information Channel (`lich`).
The CLI summary also reports the bit and error counts for accepted
M17 sync words and decoded BERT payloads, plus the number of missing
frames between received syncs and the stream and packet decode counts.
Add `--wav m17-speech.wav` to export 8 kHz, 16-bit stereo speech with
the [optional Codec 2 plugin](#optional-audio-decoders). The WAV contains
the decoded voice frames with the same samples in both channels.

### Analyzer IQ input formats

The default input is centered, channel-filtered IQ at 64 kS/s. Each sample is a headerless pair of interleaved I and Q values in IEEE 754 little-endian float32.

```sh
build/dmr_replay tests/reference/inputs/dmr_voice_64ksps.cfile \
  --events slots.csv --slot-states last_heard.csv
```

Use new output filenames for each run. The events CSV covers both slots and records the sample position on the 48 kS/s clock, the slot (0 for unknown, 1 or 2), and the pattern ID defined in `native/voice/decoder.h`. With a compatible [audio decoder plugin](#optional-audio-decoders), add `--wav ts2.wav` for 16-bit, 8 kHz mono PCM, including pauses. Audio selection defaults to TS2. Use `--slot 1` for TS1 or `--slot 0` for automatic selection.

### Raw IQ files

Raw input can be headerless complex float32 (`cf32`, the default) or interleaved unsigned bytes (`cu8`). CU8 values are normalized as `(value - 127.5) / 128`. The tuner offset is the recorded tuner center frequency minus the DMR channel frequency. For example, the default 256 kS/s profile uses a tuner center of 438.4085 MHz for a channel at 438.3125 MHz.

Set `--raw-rate` to an integer in either of the RTL-SDR ranges,
225,001–300,000 or 900,001–3,200,000 S/s. The CLI defaults to a +96 kHz
tuner offset in the lower range (+80 kHz when +96 kHz cannot fit) and
+100 kHz in the upper range. The offset magnitude plus 24 kHz must be
strictly below half the sample rate. Specify the recorded offset for
files that use a different value.

| Input rate | Default tuner offset | Decimation | Shared FIR delay in input samples |
| --- | ---: | ---: | ---: |
| 256 kS/s | +96 kHz | 4 | 123 |
| 1024 kS/s | +100 kHz | 16 | 493 |

```sh
build/dmr_replay recording.cu8 --raw-rate 256000 --raw-format cu8 \
  --channel-bw 12000 --events raw-events.csv \
  --slot-states raw-slots.csv --spectrum raw-spectrum

build/dmr_replay recording.cfile --raw-rate 1024000 --tuner-offset 250000 \
  --events offset-events.csv --spectrum offset-spectrum
```

`dmr::RawFrontend` digitally centers the channel and moves receiver DC into the filters' stopbands. It produces synchronized narrowband and wideband outputs at 64 kS/s. Rates that are multiples of 64 kS/s use integer decimation. Other rates use fractional-delay FIR phases on the same 64 kS/s clock. The narrow Hamming FIR accepts a full channel bandwidth of 6–16 kHz (12 kHz by default) and has a 2.5 kHz transition width. The wide FIR has a 21 kHz cutoff and a 4 kHz transition width. The shorter wideband filter is delay-aligned with the narrowband filter. Resampling starts at input sample 0 with zero-initialized filter history. Raw replay ends at the last input sample. The CLI computes the wideband branch when spectrum or checkpoint output is requested.

### Live RTL-SDR reception

```sh
build/dmr_replay --list-devices
build/dmr_replay --rtl 0 --channel-hz 438312500 --raw-rate 256000 \
  --gain-db 19 --seconds 60 --events live-events.csv \
  --slot-states live-slots.csv --spectrum live-spectrum --record-iq live.cu8
```

Select the device by the index from `--list-devices`. Supply the DMR channel frequency in Hz. The CLI calculates the tuner center and digital mixing offset from the selected raw profile. Set hardware frequency correction with `--ppm N`. To change channels in the CLI, start a new run. With `--seconds`, a successful run processes exactly the requested duration at the selected sample rate. Otherwise, reception runs until Ctrl+C or SIGTERM.

The CLI chooses the nearest supported RF gain and disables both AGCs. On E4000 tuners it also sets six IF stages. The default IF stage selection corresponds to `--if-gain-db 20`, yielding 21 dB total. The startup report includes tuning and gain settings. An explicit IF gain requires an E4000.

`--record-iq` writes the contiguous CU8 samples processed by the CLI. The sidecar `live.cu8.txt` records frequencies, sample rate and replay options. Replay the example capture with:

```sh
build/dmr_replay live.cu8 --raw-rate 256000 --raw-format cu8 \
  --events comparison-events.csv --slot-states comparison-slots.csv
```

The asynchronous USB reader uses a preallocated ring for 524,288 IQ pairs. The CLI reports peak ring occupancy, discarded pairs, processed pairs and DSP processing time. The ring counters measure losses at the adapter. Losses before the USB callback may go undetected because the stream has no hardware sample counter. On a reported USB error or ring overrun, the CLI finalizes output for the contiguous section and exits with an error status.

The [RTL-SDR driver](https://github.com/osmocom/rtl-sdr/blob/master/include/rtl-sdr.h) warns that rates above 2.4 MS/s can lose samples. For example, use `rtl_test -s 3200000` to check the dongle and USB connection at 3.2 MS/s. A higher raw rate widens the IQ capture. The spectrum and DMR analysis still run at 48 kS/s after channel filtering.

## Qt analyzer

Select **RTL-SDR** for live reception or choose a channel IQ or raw IQ file as the source. Set the channel and gains for live reception, then press **Start**. The GUI restores its previous source and file. A file passed on the command line takes precedence and starts replay immediately:

```sh
build/dmr_analyzer tests/reference/inputs/dmr_voice_64ksps.cfile
```

Use **SDR…** next to **Source** or **Reception → Select RTL-SDR receiver…**
to choose a connected receiver. The dialog lists device names, USB indices, and
serial numbers when available. The GUI remembers a receiver by its USB identity
when it is unique and asks you to choose again if that receiver is unavailable.
**File → Open IQ file…** selects a replay file. Press **Start** to play it.
The timeslot selector and the Start and Capture buttons remain in the main window.
Use **View → Center eye diagram and histogram** to change the plot reference
and **Reception → Track decision levels** to toggle decision-level tracking.
Use **Reception → Receive filter** to select **Root raised cosine (0.2)**
(the default), **Raised cosine (0.5)**, or **Bypass**. The RC option lets you
compare reception of sources such as ADF7021 hotspots that transmit with
RC pulse shaping. You can switch during live reception and IQ replay.
The measurement and audio decoders reacquire sync on the selected path.
Replay continues from its current position, and any active live IQ
capture continues through the switch.

The file picker uses the capture's `.txt` sidecar, when present, to select
the IQ format and profile. Raw replay uses the recorded rate and tuner
offset when available and falls back to the receiver configuration.
Real-time replay retains the final display at the end of the file.
The **Replay information** table shows playback and sync status, the sync
pattern, and the call details for both timeslots.

For RTL-SDR reception, choose **Raw IQ** or **Channel IQ** under
**Reception → Capture format**, then press **Start capture**. Both modes save a
timestamped file in the current working directory with a `.txt` sidecar.
**Raw IQ** saves the RTL-SDR's unsigned byte I/Q at the configured sample
rate as `dmr-iq-YYYYMMDD-HHMMSS-mmm.cu8`. **Channel IQ** saves the
centered, channel-filtered I/Q at 64 kS/s as
`dmr-iq-YYYYMMDD-HHMMSS-mmm.cf32`. A channel capture contains the selected
channel and supports the channel-filtered spectrum during replay.

The app starts each capture with a fresh USB buffer and locks the
frequency, bandwidth, and gains until you stop recording. **Stop capture**
saves the file while reception continues. Stopping reception also saves
the capture. Open either file in the GUI with its sidecar alongside it to
select the corresponding replay source automatically.

Audio, timeslot selection, trigger threshold, centering and decision-level tracking can be changed during reception. Live reception also supports changing the channel, RF gain and E4000 IF gain. The frequency control steps in 250 Hz increments. Retuning keeps the device open and starts a new reception segment with fresh synchronization and cleared slot histories. RX bandwidth changes apply at a block boundary for live and raw IQ sources. Arrow controls apply immediately and typed values apply on confirmation. Source and device selection are locked during analysis.

The RF gain menu lists the steps reported by librtlsdr for the selected
device. The E4000 IF menu lists the exact total gains obtainable from its
six programmable stages (3–56 dB). Its default is 21 dB. Other tuners
leave the IF menu disabled. The menus populate after the first successful
start for the selected device, and the known choices remain available
between runs on that device. The GUI migrates older IF settings to their
previously applied totals.

The **Both** audio option plays TS1 on the left channel and TS2 on the right, with silence on either channel when its slot has no decoded audio. It requires a stereo-capable output. **Both - Downmix** averages the two slot signals and plays the mix on both stereo channels. **Auto**, **TS1** and **TS2** decode a single slot and play the same signal on both stereo channels. A mono-only device can play the downmix or single-slot signal through its single channel. **Audio → Output device** lists available outputs and offers **System default**. When the saved output is unplugged, playback uses the system default until it returns. Audio prefers 8 kHz stereo PCM. For other device formats it repeats or drops frames and maps them to the output channels. A bounded audio buffer decouples playback from DSP, allowing analysis to continue during slow output or device changes.

### M17 reception

Enable the Qt analyzer in CMake to use M17 in the GUI.

```sh
cmake -S . -B build -DDMR_BUILD_GUI=ON
cmake --build build --target dmr_analyzer
build/dmr_analyzer m17-clean.cf32
```

Use **Reception → Protocol** to select DMR or M17 before starting.
DMR is the default. New IQ captures store the protocol in their
`.txt` sidecar, and the GUI selects it when opening a tagged recording.
For untagged captures, choose the protocol and source format manually.
M17 supports centered Channel IQ at 48 and 64 kS/s, plus the existing
raw IQ and live input paths. Its default receive filter is RRC with
roll-off 0.5. Select **Bypass** to compare without that filter.

The reception panel shows the frame type and the Link Setup Frame (LSF)
CRC. A valid LSF supplies the source and destination callsigns. The
eye diagram, deviation histogram, tone deviations, RMS and spectral
displays use the same presentation as in DMR mode. When replay starts
mid-transmission, six LICH chunks and a valid CRC recover the callsigns
and stream type. **Decode Audio** plays unencrypted 3200-bit/s voice or
the 1600-bit/s voice portion of Voice+Data on both output channels when
the Codec 2 plugin is installed. **Stream data** shows the data bytes in
hexadecimal. Completed packets have a separate CRC indication, and valid
SMS packets show their UTF-8 message.

- **Sync BER** measures bit errors in accepted 16-bit M17 sync words.
- **BERT BER** compares decoded test payload bits with the PRBS9 sequence
  after sequence synchronization. This measurement requires a BERT
  transmission and includes bits that remain in error after FEC.
- **Lost frames** counts missing 40 ms frame positions bracketed by
  received syncs while tracking. Idle time and a truncated recording
  tail are excluded.

See the [M17 receiver architecture](Receiver.md#m17-timing-and-measurements)
for the measurement path and tracking limits.

### Measurements and plots

The **Measurements** table groups the signal and modulation readings.
Related readings share a row, with the column order given in the row
label. The spectrum readings appear below the channel spectrum. A dash
marks a measurement that is unavailable for the current input or signal.
**Elapsed time** starts over each time the sync status changes to
**Sync locked · measuring** and holds its last value when measurement stops.
Channel SNR, sync correlation, and the modulation readings use exponential
smoothing with a two-second time constant during measurement. The first
valid values appear immediately, followed by updates at roughly four per
second or less, even when the plots update faster. The table holds the
values when measurement stops.

**Sync BER** estimates the bit error rate from the known 48-bit DMR sync
words. It divides the total bit mismatches by the total bits in up to 64
recently accepted sync words. The analyzer makes four-level decisions
before error correction and counts only sync words detected without
fallback smoothing. The table shows a dash until a BER is available
and holds the last reading outside **Sync locked · measuring**. Since
missed sync words and payload bits are outside the sample, this estimate
can understate the error rate on a poor signal.

**Voice BER** estimates errors among the protected information bits reported
by the optional audio decoder plugin. The table averages up to 120 measured
voice frames across the received timeslots, including when playback is muted.
The mbelib adapter observes 24 information bits in the two Golay-protected
groups of each 72-bit voice frame. Parity bits, unprotected bits, and lost
frames are outside this estimate. The table keeps the last value during voice
pauses and shows a dash until a plugin supplies the required statistics.

By default, power measurements are relative to the digital IQ scale. **dBFS** expresses
power relative to full scale, **dBFS/Hz** expresses power spectral density
relative to that scale per hertz, and **dBc** expresses a power ratio relative
to the measured channel power. Receiver gain and filtering affect these
readings. An absolute reading in dBm requires a calibrated receiver. See
[Power calibration](#power-calibration) to enable absolute units in the GUI.

#### Spectrum and RF power

The **channel spectrum** shows power spectral density (PSD) versus frequency
offset from the tuned channel over ±12.5 kHz by default. The default 4,096-point FFT
at 48 kS/s uses a Hann window and 50% overlap, with bins about 11.72 Hz apart. The
display averages up to 12 active windows in linear power and updates every
second active window. For this gate, a window is active when its mean
narrowband IQ power meets the trigger threshold. The **channel power** in
dBFS comes from integrating the PSD over the central 12.5 kHz channel
(−6.25 to +6.25 kHz), including noise in that band. The numerical readings
below the spectrum use exponential smoothing with a two-second time
constant and refresh up to four times per second while new active
spectra are available. They hold their last values during idle periods.
Solid blue-gray lines mark the channel edges at ±6.25 kHz. Dashed amber
lines mark the measured OBW99 limits when available. They follow the
smoothed reading and can be asymmetric about the channel center.

The analyzer uses the channel-filtered spectrum for narrowband IQ files.
Live reception and raw IQ replay use the wide analysis branch for the
spectrum and the following additional measurements. The CLI can also take
a separate synchronized wideband file.

| Measurement | What it means |
| --- | --- |
| **OBW99** (kHz) | The span between the 0.5% and 99.5% cumulative power points within ±10 kHz. The noise baseline and residual are estimated from bins 18.75–19.5 kHz on both sides. If the estimated residual after noise subtraction reaches 1% of the corrected power in the search band, the GUI shows a dash and hides the OBW99 markers. The CLI reports `nan` for that reading. |
| **ACP lower and upper** (dBc) | The total power in each adjacent 12.5 kHz band divided by the central channel power. The lower band runs from −18.75 to −6.25 kHz and the upper band from +6.25 to +18.75 kHz. These readings include noise and any other signals present in the adjacent bands. More negative values mean less adjacent power relative to the channel. |
| **Out-of-channel power, noise-corrected** (dBc) | The sum of both adjacent bands after subtracting the estimated noise density from each bin and clipping negative results to zero. It is expressed relative to the central channel power. It covers the two measured adjacent bands. |
| **Noise density** (dBFS/Hz) | The median PSD in the side regions 20.5–22 kHz from the channel center. The analyzer uses it for noise subtraction and exports it in `spectrum.txt`. A signal in either side region can bias this estimate. |
| **ACP near noise floor** | The analyzer flags ACP when the weaker adjacent band is below four times the estimated noise power in a 12.5 kHz band, about 6 dB above the floor. Treat that adjacent-channel reading as noise-limited. |

**Channel SNR** in dB is a separate estimate from the narrowband timing
path. While the RF gate is open, it averages power above the trigger as
signal plus noise. While the gate is closed, it averages power below the
gate-off threshold, 3 dB below the trigger, as noise. SNR is the ratio of
the estimated signal power after noise subtraction to the estimated noise.
Each gate opening starts a fresh signal average. The GUI smooths SNR when
the sync status is **Sync locked · measuring** and a valid estimate is
available. At other times it holds the last valid estimate.
It shows a dash until the first valid estimate for the current reception
segment. Long transmissions with few pauses can leave the noise estimate stale.

#### Waterfall

The **waterfall** shows recent PSD versus frequency and time, including
reception pauses. Frequency is on the horizontal axis. In the 2D view,
new rows appear at the bottom and scroll upward. Each of the 512 columns
averages its FFT bins in linear power.
With the default FFT size, rows are spaced by 85.33 ms and the display
holds about 20 seconds of history. The time axis follows the configured
FFT size. The color scale maps PSD to color with labeled 10 dB ticks.

Select **View → 3D Waterfall** during reception or replay to show the same
history as a perspective surface. Frequency runs from left to right, the
newest rows are in front, and both height and color represent PSD on the
waterfall scale. The surface uses OpenGL 3.2 and 2×2 supersampling to reduce
shimmer as fine detail moves across pixels. The 2D view is the default.

In the 2D view, hover over populated history to measure the mean PSD in a 10 × 10
screen-pixel area. The measurement clips at the edges, averages in linear
power, then converts to the displayed density unit and marks the result on
the color scale.
The covered time and frequency span depend on the displayed plot size.

#### 4FSK modulation and symbol timing

The analyzer fits four equally spaced frequency levels to consecutive
windows of 256 verified symbol decisions, advancing by 64 symbols per fit.
It estimates the center and inner deviation together. Nominal DMR 4FSK
deviations are ±648 Hz and ±1,944 Hz from the carrier.
[ETSI TS 102 361-1, Table 10.3](https://www.etsi.org/deliver/etsi_ts/102300_102399/10236101/02.07.01_60/ts_10236101v020701p.pdf#page=113)

| Measurement | What it means |
| --- | --- |
| **Carrier offset / Δf (RX)** (Hz) | The fitted center of the four symbol levels relative to the receiver's tuned channel center. A positive offset places the signal above the tuned center. The reading includes any receiver frequency error. |
| **Symmetric inner / outer fit** (Hz) | The distances from the center to the inner and outer levels of the equally spaced model. In this fit, the outer deviation is three times the inner deviation. |
| **Per-tone deviation** (Hz) | Four independently measured tone positions, shown from lowest to highest relative to their common center. The center gives all four tones equal weight regardless of how often each occurs. |
| **Pair-center asymmetry** (Hz) | The midpoint of the two inner tones minus the midpoint of the two outer tones. A positive value puts the inner pair higher in frequency. A common shift of all tones cancels. Zero means the pairs share a center, even if the inner-to-outer spacing differs from the nominal DMR spacing. |
| **RMS decision error** (Hz) | The root-mean-square difference between each measured symbol and the fitted level assigned to it. Larger values mean a wider spread around the decision levels. This is a decision residual rather than a bit error rate. |
| **Relative RMS** | The RMS decision error divided by the fitted inner deviation. For example, 0.05 means the RMS error is 5% of the inner deviation. |
| **Sync correlation** | The normalized similarity between the received 24-symbol sync field and a known DMR sync pattern. Values closer to 1 indicate a closer match. The panel names the matched pattern and shows whether timing is searching, locked, or locked with valid measurements. |

The plot markers use the last 64 valid fits for the individual tones.
Independent tone estimates start from the symmetric fit and refine each tone's
mean using the nearer decisions. The **Measurements** table smooths valid
fits for carrier offset, deviation, and RMS along with the individual tones.
**Modulation readings held** indicates that the latest fit was rejected.
The CLI exports the symmetric fit and validity for each window. With centering
enabled, the eye and histogram subtract a separately smoothed carrier
estimate from the plotted data. The carrier-offset readout remains relative
to the tuned center.

**View → Symbol level statistics…** opens a separate window for DMR or M17.
It shows each level's count, mean and sample standard deviation, adjacent
spacing and separation, and residuals from an affine offset-and-gain fit.
Use the checkboxes to select which levels determine the fit and **Reset** to
start a new window. The count threshold marks preliminary results. For an
offline export, use `--level-stats levels.jsonl` with `dmr_replay`.
[Measurement definitions, JSONL fields and replay examples](docs/modulation-analysis-m1.md)

Use `--symbol-history history.json` in offline IQ replay to export
symbol statistics conditioned on the preceding and following decisions.
DMR also exports separate statistics for identified timeslots.
[Symbol history definitions and replay examples](docs/modulation-analysis-m2.md)

**View → Symbol transition matrix…** shows transitions between adjacent
decisions. Use the previous, current and next symbol selectors to filter
the eye and histogram. The orange line marks the decision sample in the
filtered eye. **Clear filters** restores the full plots.
[Cohort controls and verification](docs/modulation-analysis-m3.md)

- **4FSK eye diagram.** Overlays two-symbol traces from the matched-filter
  frequency signal. Time in milliseconds is horizontal and frequency
  deviation in Hz is vertical. The density of the traces shows how runs of
  symbols transition between the four levels. A more open eye around the
  sampling instant indicates greater separation between the levels.
- **Decision-level histogram.** Counts the latest 512 verified symbol
  decisions in 160 frequency bins. Frequency deviation is horizontal and
  the count per bin is vertical. The peak spacing shows the measured
  deviation, while the peak widths show the spread of the decisions.

Independently measured inner tones appear as dashed yellow guides and
outer tones as solid pink guides. They run horizontally in the eye and
vertically in the histogram. Hovering reads the frequency deviation in Hz
from the eye's vertical position or the histogram's horizontal position.

#### Reception status and counters

The elapsed time is measured on the 48 kS/s signal clock. Slot state and
addresses are decoded from received bursts and Link Control. For each
timeslot, the GUI shows the last known source and either a talkgroup or an
individual destination radio ID. See [Link Control and Last Heard](#link-control-and-last-heard)
for the timeout and export behavior.

The CLI reports processed 48 kS/s samples, accepted syncs, verified symbols,
eye frames, slot events, voice bursts for the selected slot, and emitted PCM
samples. Eye frames are timing captures containing multiple two-symbol
traces. In live mode the CLI also reports processed IQ pairs, DSP processing
time, and peak occupancy and dropped pairs at the USB adapter ring. See
[Live RTL-SDR reception](#live-rtl-sdr-reception) for what the loss counter
can detect.

### Receiver and display settings

On Linux the GUI stores settings in `~/.config/dmr-analyzer/receiver.ini`, or under `$XDG_CONFIG_HOME/dmr-analyzer/` when set. The file also stores control values and window geometry. The SDR section is initialized on the first live or raw reception and read on each **Start**. The display section is read when the application opens.

Open **Tools → Edit configuration…** to change the receiver, display, or manual
calibration settings in a validated form. **Restore Defaults** applies to the
current tab. Saved receiver changes take effect at the next **Start**. Display
and manual calibration changes take effect after restarting the application.

```ini
[sdr]
sample_rate=256000
tuner_offset_hz=96000
frequency_correction_ppm=0

[display]
update_interval_ms=80
noise_floor_dbfs_hz=-110
spectrum_bins=4096
spectrum_window=hann
spectrum_bandwidth_hz=25000
histogram_max_count=50
deviation_half_range_hz=4000
eye_trace_count=200
```

Set `sample_rate` in the `[sdr]` section to any of the supported raw rates above. The tuner offset keeps receiver DC away from the channel. For example, set `tuner_offset_hz=80000` at 225,001 S/s. A raw replay sidecar can specify the capture's own rate and offset. Frequency correction is a signed integer in ppm and applies to the SDR hardware during live reception. Channel-filtered files always use 64 kS/s.

`update_interval_ms` controls how often the spectrum, waterfall, 4FSK eye,
histogram, and their live readings refresh. It accepts integers from 20
to 1000 ms and defaults to 80 ms (about 12.5 updates per second). Higher
values reduce display work. Updates align with DSP block boundaries.
Restart the GUI after changing this setting. The FFT and waterfall row
cadence, decoding, and audio playback are independent of this setting.

`spectrum_bins` sets the FFT size shared by the GUI spectrum and waterfall.
It accepts powers of two from 512 to 16,384. The FFT bin spacing is
`48000 / spectrum_bins` Hz. Larger FFTs cover a longer interval per
waterfall row. Missing or invalid FFT settings default to 4096 bins and a
Hann window. Restart the GUI after editing these settings.

`spectrum_bandwidth_hz` sets the total frequency span shared by the GUI
spectrum and waterfall. It accepts integers from 1000 to 48000 Hz and
defaults to 25000 Hz (±12.5 kHz) when missing or invalid. For example,
`spectrum_bandwidth_hz=12500` displays ±6.25 kHz around the tuned channel.
The FFT bin spacing and measurement bands are independent of this setting.
Restart the GUI after changing it.

The display noise floor sets the lower limit for both the spectrum and waterfall. It accepts integer values from −300 to −51 dBFS/Hz. The spectrum upper limit tracks the strongest visible bin with 8 dB of headroom, a minimum 10 dB span and a ceiling of 0 dBFS/Hz. The waterfall upper limit is fixed at −50 dBFS/Hz. The histogram maximum is the number of symbols per bin at the top of the plot. The deviation half-range sets the positive and negative axis limits for both the eye and histogram. The eye overlays up to `eye_trace_count` recent valid traces. Values from 1 to 2000 are accepted. Missing or invalid values use the default of 200.

#### FFT window selection

Set `spectrum_window` in the `[display]` section to choose the window for
the GUI spectrum and waterfall. When a carrier falls between FFT bins, some
of its energy appears in other bins as spectral leakage. The window shapes
this energy around the carrier. A narrower main lobe helps separate close
carriers of similar strength. Lower sidelobes help reveal weak signals
outside the main lobe of a strong carrier. Bin spacing depends on the FFT
size, while the ability to resolve signals also depends on the window.

| `spectrum_window` | When to use it |
| --- | --- |
| `hann` (default) | General-purpose DMR monitoring. It balances peak width and leakage suppression, with sidelobes that fall off quickly away from strong carriers. |
| `hamming` | Inspecting weak features just beyond the main lobe of a strong carrier. Its main lobe is about as wide as Hann's and its first sidelobes are lower, but its distant sidelobes fall off more slowly. |
| `blackman` | Looking for weak emissions or spurs around a strong signal when Hann or Hamming leakage obscures them. Its lower sidelobes come with a wider main lobe. |
| `blackman-harris` | Looking for very weak spurs or adjacent-channel energy beyond the main lobe of a much stronger signal. It offers the strongest sidelobe suppression and the widest main lobe of the available windows. |
| `rectangular` | Separating closely spaced carriers of similar strength or inspecting a test tone aligned with an FFT bin. It has the narrowest main lobe and the strongest leakage for carriers between bins. |

Windowing changes how energy is distributed across bins, so peak heights and
measurements such as OBW99 and ACP can change. Keep the FFT size and window
fixed when comparing those readings across captures.

#### Power calibration

For live RTL-SDR reception, **Tools → Calibrate power…** measures and saves a
correction for each usable RF gain at the selected IF gain.

1. Stop reception and select **RTL-SDR**, the device and the channel to
   calibrate. On an E4000, select the desired IF gain. To populate the
   IF gain list, start and stop reception once after selecting the device.
2. Connect an RF generator using a cable and suitable attenuation. Feed a
   stable unmodulated carrier near the selected channel center. With the
   tuner offset set to zero, put the carrier approximately 1 kHz away from
   the channel center to avoid the receiver's DC component.
3. Click **Calibrate power…** and enter the actual power in **dBm** at the
   receiver input, accounting for cable and attenuator losses. Leave the
   carrier on until the sweep finishes.

The calibration uses the same integrated channel power as live reception.
It skips settings with too little carrier power relative to the background,
unstable power or frequency, or insufficient ADC headroom. It merges valid
results into the `[power_calibration]` section of `receiver.ini`. A repeat
at a different generator level can fill gaps. A repeat with a different
E4000 IF gain adds measurements for that IF gain. Cancelling leaves the
saved corrections intact.

Automatic corrections are matched by the SDR's USB identity, exact channel
frequency, sample rate, tuner offset, frequency correction, bandwidth, and
applied RF and IF gains. Use distinct USB serial numbers for separate
adapters of the same model. Settings without an automatic match use the
manual correction below if it matches, or digital units otherwise.
Delete the `[power_calibration]` section with the application closed to
remove automatic corrections.

##### Manual calibration

The optional `power_calibration_offset_db` setting in the existing
`[display]` section of `receiver.ini` adds a fixed correction to the GUI's
power readings. The correction is the known RF power at the receiver input
in dBm minus the analyzer's channel power reading in dBFS.

1. Start with the calibration settings removed so that the display reads
   in dBFS. Fix the RF gain, IF gain where applicable, sample rate, and
   receive profile you intend to use.
2. Connect an RF signal generator through a cable and suitable attenuation.
   Account for cable and attenuator losses to find the power at the RTL-SDR
   input. Feed an unmodulated carrier near the tuned channel center. Choose a
   level well above the noise and trigger threshold and below overload.
3. Use the GUI's integrated **Channel power** reading. If the receiver
   input is −80 dBm and the analyzer reports −45 dBFS, add this setting:

   ```ini
   [display]
   power_calibration_offset_db=-35
   power_calibration_rf_gain_db=19.2
   power_calibration_if_gain_db=21
   ```

4. Restart the analyzer. Check a second generator level in the same setup.
   A 10 dB change at the input should produce about 10 dB of change on the
   display.

With a matching calibration, channel power is displayed in **dBm**. The spectrum
axis, waterfall color scale, and waterfall cursor readout use **dBm/Hz**.
With no matching automatic or manual correction, the display uses **dBFS**
and **dBFS/Hz**. The trigger threshold, configured display noise floor,
and CLI exports use digital units. Relative measurements such as ACP and
SNR keep their existing units.

Both gain fields are optional. Set the RF field to the gain shown by the
receiver in dB, with up to one decimal place. Set the IF field to the
total IF gain in whole dB on E4000 tuners. Enter `21` for the E4000
default and omit the IF field on tuners without adjustable IF gain.
Every specified field must match the applied gain exactly. A mismatch,
an invalid gain field, or an unknown required gain uses digital units.
With both gain fields omitted, the offset applies as in the original
offset-only configuration.

When gain matching is configured, changing a live gain restarts USB
sampling and starts a fresh spectrum and waterfall. This keeps samples
from different gain settings out of the same power measurement. Returning
to the reference gains restores the calibrated units. For IQ replay,
matching uses the `rf_gain_db` and `if_gain_db` fields in the recording's
`.txt` sidecar, which new CLI captures record. A recording without the
required metadata uses digital units.

This is a single-point calibration at the receiver input. Recalibrate when
changing the SDR, frequency range, sample rate, or receive profile. Use
a calibration measured at the gain combination you want to use.
It applies one correction across the spectrum, so accuracy away from the
reference frequency depends on how flat the receive path is.

### Interface language

English is the source language. Qt loads the embedded German translation at startup for a German system locale. To select German for one launch:

```sh
LC_ALL=de_DE.UTF-8 build/dmr_analyzer
```

Edit [the German catalog](gui/i18n/dmr_analyzer_de.ts) in Qt Linguist. After changing source strings, update the catalog with Qt's `lupdate`:

```sh
lupdate gui -source-language en -target-language de -locations none -ts gui/i18n/dmr_analyzer_de.ts
```

Both GUI builds compile the catalog with `lrelease` and embed it as a Qt resource.

## Optional audio decoders

The GUI checks for a compatible plugin when reception starts. Stop and start
reception after installing one. With no compatible plugin, the GUI shows
**No audio decoder installed** and continues to report measurements and slot
metadata. The CLI loads a plugin only when `--wav` is requested. It reports
an error if no compatible plugin is available.

On Linux, build the optional mbelib plugin locally with Git and a C compiler:

```sh
tools/build-mbelib-plugin.sh
```

Like [OnAir's local codec build](https://on-air.dev/docs/codecs/), the script
fetches upstream source and compiles it on the user's machine. It uses a pinned
mbelib revision and installs the plugin and notices for the current user.
Read the [upstream patent notice](https://github.com/szechyjs/mbelib#readme)
before building or using it. The analyzer and its AppImage workflow neither
run the script nor package the plugin.

For M17 speech, install the Codec 2 development library and pkg-config,
then build the optional plugin against the installed library.

```sh
tools/build-codec2-plugin.sh
```

The Codec 2 plugin accepts the frame identifiers `codec2-3200` and
`codec2-1600`. Both consume eight bytes per codec frame. They return,
respectively, 160 and 320 samples at 8 kHz. A 40 ms M17 frame carries
two 3200-bit/s codec frames or one 1600-bit/s frame plus eight data bytes.
See the [Codec 2 project](https://github.com/drowe67/codec2) for the library.

The loader searches for `dmr-audio-*.so` under
`$XDG_DATA_HOME/dmr-analyzer/decoders` (usually
`~/.local/share/dmr-analyzer/decoders`). Set `DMR_AUDIO_DECODER_DIR` to an
absolute path to override it for the loader and installers. Both scripts
accept an absolute destination as their argument. Only put trusted plugins in
that directory, since they run inside the analyzer process.

The [versioned C interface](include/dmr/audio_decoder_plugin.h) lets plugins
accept frame formats by identifier and return signed 16-bit mono PCM. It uses
separate plugin state for independent streams. The analyzer currently requests
`dmr.voice.channel-frame.v1`, a 9-byte, 72-bit voice frame in DMR air order,
packed most-significant bit first. For each frame it expects 160 samples at
8 kHz. The host checks shared objects in filename order and uses the first one
whose ABI and format match.
Plugins can also export the optional `dmr_audio_decoder_decode_with_stats_v1`
entry point to report estimated bit errors and the number of bits observed
for each decoded frame. Existing v1 plugins continue to provide PCM through
their original entry point. Rebuild the local mbelib plugin with the script
above and restart reception to make **Voice BER** available.

## CLI analysis exports

### Link Control and Last Heard

The core tracks both timeslots independently of audio selection. It validates Full Link Control from Voice LC Headers and Terminators using the Golay slot type, BPTC(196,96) and masked Reed–Solomon check bytes. Embedded LC supports joining a call already in progress. Fragments B through E must be 2,880 samples apart in the same slot and pass row, column and five-bit checksum checks.

The GUI appends the transmitted **Talker Alias** to the source ID as
`, TA: …` once it has received the complete alias and identified the talker.
It supports the standard Embedded LC format, including 7-bit ASCII,
8-bit Latin-1, UTF-8, and UTF-16BE. A new call on that slot clears the
previous alias.
[ETSI TS 102 361-2, sections 5.4.3 and 7.1.1.4–5](https://www.etsi.org/deliver/etsi_ts/102300_102399/10236102/02.05.01_60/ts_10236102v020501p.pdf#page=74)

`--slot-states FILE.csv` records the first event and subsequent changes when the state is sampled at event positions and at EOF. The columns `ts1_state,ts1_tg,ts1_source` and `ts2_state,ts2_tg,ts2_source` describe each slot, with timestamps on the 48 kS/s clock. The appended `ts1_destination_type,ts1_destination,ts2_destination_type,ts2_destination` columns describe the latest valid voice call destination. The type is `group` for a talkgroup or `individual` for a radio ID. Unknown fields are empty. The `tg` columns retain the last group talkgroup across individual calls. Events without a known slot leave the IDs as they are.

`dmr::SlotState::snapshot(sample)` also reports state during pauses. A slot shows **No signal** after 21,600 samples (450 ms) without a qualifying event. Its last known addresses persist for the current reception segment.

### Modulation and diagnostics

`--measurements DIR` enables measurement exports from verified timing symbols. The CSV symbol counter advances only when timing supplies a verified symbol.

| Output | Contents |
| --- | --- |
| `modulation.csv` | One fit per 256-symbol window with a 64-symbol hop. Columns record symbol count, fit validity, receiver-relative carrier offset, inner and outer deviation, RMS decision residual, RMS relative to inner deviation, and smoothed display center. The outer deviation is three times the fitted inner deviation. Invalid fits retain the previous valid values, with the flag describing the current fit. |
| `histogram.u32` | Final histogram of the latest 512 verified symbols, with 160 little-endian uint32 bins spanning −3500 to +3500 Hz. |
| `eye.u32` | Final density of the latest 200 valid 20-sample traces, as 300 rows × 480 columns of little-endian uint32 values. The first row is +3500 Hz. |

Both density exports subtract the same display center. The Qt-independent API in `src/modulation.hpp` also supports uncentered output.

`--block-size 1,7,2,4093` cycles through the specified IQ block sizes. `--checkpoints DIR` writes float32 frontend intermediates and verified symbols. For raw input it also exports synchronized `channel64.cf32` and `wide64.cf32` streams.

### Spectrum and waterfall

`--spectrum DIR` exports the final spectral snapshot and recent history. A channel-filtered input reports the energy after filtering. For wideband measurements, use raw input or provide a second centered 64 kS/s CF32 stream with `--wide-iq WIDE.cf32`. The two files must have the same length, center frequency, time origin and sample clock. Activity detection uses the narrowband stream.

| Output | Contents |
| --- | --- |
| `spectrum.csv` | Last published PSD over ±12.5 kHz in dBFS/Hz. The 4096-point FFT uses a Hann window, 50% overlap and a 48 kS/s sample rate. A window is active at a mean narrowband power of at least −75 dBFS. The PSD averages up to 12 active windows in linear power and publishes every second active window. With fewer than two active windows, the CSV contains only its header. |
| `waterfall.ppm` | 512 × 235 color image with the newest row at the top. Each row represents 4096 samples at 48 kS/s (85.33 ms), for about 20 seconds of history including pauses. The CLI palette spans −100 to −50 dBFS/Hz with gamma 0.6. Empty rows use the background color. |
| `spectrum.txt` | Input profile, window and row counts, and exclusive end positions on the 48 kS/s clock. With an active wideband spectrum it also records OBW99 within ±10 kHz, ACP, noise-corrected out-of-channel power, channel power, noise density and the `floor_limited` flag. Noise density is estimated from FFT bins 20.5–22 kHz from center. |

The spectrum implementation in `src/spectrum.hpp` retains up to 235 waterfall rows. `row_by_age(0)` returns the newest row and `rows` counts all generated rows.

## DSP pipeline

The FM discriminator converts the phase difference between successive IQ
samples to frequency in Hz. FM and squared magnitude use the same 3:4
polyphase resampler. Use `--rx-filter rrc-0.2|rc-0.5|bypass` to select the
48 kS/s receive filter. Both FIRs have 101 taps and a matching 50-sample
power delay. Bypass skips the FIR and power delay. `--rrc-bypass` is an
alias for `--rx-filter bypass`. File input ends without IQ padding.

GUI live reception and replay use the same parallel pipeline. The USB reader runs as `dmr-usb` during live reception. The two symmetric RF filters use separate I/Q buffers and eight partial sums. On GCC/x86-64 Linux, the frontend selects an AVX2 implementation at runtime when supported. On x86 with GCC or Clang, the FFT selects an AVX implementation at runtime when available and uses a scalar implementation on other systems.

| Thread | Work |
| --- | --- |
| `dmr-rf` | Read input, convert CU8, mix to baseband, and filter raw IQ to the two 64 kS/s streams. |
| `dmr-channel` | Resample IQ, compute spectrum and waterfall, demodulate FM and apply the symbol matched filter. |
| `dmr-timing` | Detect bursts, synchronize, recover symbol timing and collect eye traces and modulation fits. |
| `dmr-voice` | Decode voice, maintain slot state and deliver PCM. |
| `dmr-plots` | Prepare histogram and eye density, and render the waterfall and eye pixel buffers. |

DSP stages consume blocks in reception order. Each handoff queues up to four waiting blocks and applies backpressure when full. At the configured display interval (80 ms of signal time by default), measurements from the same block are assembled into a display job with the complete waterfall history. The plot worker keeps at most one waiting job, replacing it with a newer one if needed. Qt paints the axes, curves and immutable image buffers from the latest completed snapshot. At EOF the stages drain and the final snapshot is published. Use `top -H -p "$(pidof -s dmr_analyzer)"` to see per-thread CPU usage.

## Tests and reference data

The basic C++ tests run without an IQ capture. The extended suite uses the
fixtures in [tests/reference](tests/reference/) and requires Python 3 and
NumPy. These are the inputs and expected results used by the current
tests. The 64 kS/s voice capture is replayed against a fixed baseline
from the standalone CLI at commit `1967599`. The baseline contains the
frontend checkpoints, verified symbols, modulation and spectrum readings,
eye and waterfall rasters, slot events and states, and TS2 PCM.

The project maintainer generated the recordings in these fixtures and
authorizes their redistribution with the regression test data.

To verify the checked-in fixtures, run:

```sh
(cd tests/reference && sha256sum --check SHA256SUMS)
```

Enable the extended suite in CMake by setting `DMR_REFERENCE_DIR` to the
bundled fixture directory.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DDMR_BUILD_GUI=ON \
  -DDMR_REFERENCE_DIR="$PWD/tests/reference"
cmake --build build -j
ctest --test-dir build --output-on-failure
```

For the CLI and Qt-independent session tests with GNU Make, run
`make -j test DMR_REFERENCE_DIR="$PWD/tests/reference"`.

The reference suite runs without a decoder by default. To include PCM and
the Qt-independent GUI session audio tests, install the plugin and configure
CMake with `-DDMR_REFERENCE_AUDIO=ON`, or pass `DMR_REFERENCE_AUDIO=1` to
GNU Make.

- The reference replay compares FM at 64 and 48 kS/s, RRC output and verified symbols with an absolute tolerance of 0.03 Hz, linear power with a tolerance of 3 × 10⁻⁹, all 322 slot events, and Last Heard timestamps and fields. It also checks modulation and spectrum exports, including a synthetic synchronized wideband input.
- The voice capture yields 84 TS2 voice bursts. With audio testing enabled, TS2 PCM must match the baseline sample for sample, including when input block sizes change. TS1 PCM must be silent.
- The `slot_state` test covers separate call data for each slot, late entry through Embedded LC, individual calls, timeouts, error correction and rejection of invalid or incomplete LC.
- Raw frontend tests cover frequency translation, branch alignment and DC rejection at both rates. The reference suite compares against NumPy convolution, varies block boundaries, checks both raw formats, and decodes a synthesized raw stream with DC and an adjacent carrier.
- The live-input fixture replays stored data through the USB callback and checks device selection, both rates, gains, replay parity, interruption, overrun and device loss.
- With audio testing enabled, `gui_session` tests real-time replay, PCM parity with the CLI, switching slots mid-call and restart without Qt. The optional `qt_replay` test opens the GUI on the Qt offscreen platform and checks the slot display, controls and end-of-file behavior.
