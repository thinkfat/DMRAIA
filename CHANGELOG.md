# Changelog

## v2.0.0 · 2026-12-30

### Added

- DMR and M17 symbol-level statistics with an affine gain and offset
  fit, symbol history, transition matrices, and cohort filters for
  histograms and eye diagrams.
  [Symbol measurements](docs/modulation-analysis-m1.md) ·
  [Symbol history](docs/modulation-analysis-m2.md) ·
  [Conditioned plots](docs/modulation-analysis-m3.md)
- A protocol-independent FM analysis path with narrow and wide input
  selections, an oscilloscope with edge triggering and optional sinc
  reconstruction, square-wave measurements, and a baseband spectrum
  with harmonic markers and THD.
  [FM measurement path](docs/modulation-analysis-m5.md) ·
  [Oscilloscope](docs/modulation-analysis-m6.md) ·
  [Baseband spectrum](docs/modulation-analysis-m7.md)
- Manual modulation frequency-response and input-level sweeps with
  repeatable measurement points, reference selection, and CSV and JSON
  export.
  [Manual sweeps](docs/modulation-analysis-m8.md)
- FM reference reconstruction and residual analysis for DMR and M17
  captures with known symbol sequences. The transfer view adds static
  deviation curves and a coherence-qualified Welch response with
  magnitude, phase, and group delay.
  [Reference and residual analysis](docs/modulation-analysis-m9.md) ·
  [Transfer analysis](docs/modulation-analysis-m10.md)
- Offline exports for the new measurements and tools to prepare
  exploratory symbol references from DMR receiver decisions.
  [Receiver-decision tools](docs/dmr-decision-reference.md)

## v1.1.1 · 2026-12-12

### Fixed

- Fixed a crash when the power calibration result dialog stayed open.
  The progress timer now stops before the calibration result is read.

## v1.1.0 · 2026-12-12

### Added

- M17 reception in the GUI and CLI with 48 or 64 kS/s Channel IQ replay
  and an RRC receive filter with roll-off 0.5. Select the protocol in
  **Reception → Protocol** or with `--protocol m17`. New IQ captures
  record the protocol in their metadata.
- M17 callsigns and CRC status from Link Setup Frames and reconstructed
  stream LICH. The analyzer reports sync BER, PRBS9 BERT BER, and missing
  frames separately. CRC-verified SMS packets appear as UTF-8 text.
- An optional Codec 2 plugin for 3200-bit/s voice and 1600-bit/s
  Voice+Data streams. Audio plays on both stereo channels, and the CLI
  can export stereo WAV.
- A WAV-to-IQ tool and conformance-based replay tests for M17.
- An optional OpenGL 3D waterfall with 2×2 supersampling.

### Changed

- CMake builds include M17 by default. DMR is the default receive protocol.
- New rows enter the 2D waterfall at the bottom and scroll upward.

### Fixed

- OBW99 is withheld when residual noise exceeds the one-percent power
  budget, preventing inflated bandwidth readings on weak signals.
- Qt's headless platforms use the 2D waterfall, avoiding a startup crash
  on systems where the platform plugin cannot host an OpenGL widget.

## v1.0.1 · 2026-12-10

### Added

- The spectrum and waterfall share a configurable frequency span.
  Set `spectrum_bandwidth_hz` in the display settings.
- The spectrum marks the channel edges at ±6.25 kHz and labels the
  measured OBW99 limits when available.
- The About dialog includes a description, author, copyright, and license.
- GitHub Actions builds and tests the analyzer on Apple Silicon. Version
  tags publish an arm64 macOS disk image and its SHA-256 checksum
  alongside the Linux AppImage.

## v1.0.0 · 2026-12-07

### Added

- The **Reception** menu offers a receiver selection dialog and a choice
  of **Raw IQ** or **Channel IQ** capture. The **Audio** menu selects an
  output device, and a validated configuration editor is available.
- Select **Root raised cosine (0.2)**, **Raised cosine (0.5)**, or **Bypass**
  during live reception or IQ replay. Timing and decoding reacquire sync
  after a switch, and live capture and replay continue.
- **Sync BER** estimates bit errors in recognized DMR sync words.
  **Voice BER** estimates errors in protected speech bits with an updated
  optional decoder plugin. Existing plugins still support audio playback.
- The analyzer accepts all supported RTL-SDR sample rates and exposes the
  plot refresh interval in the configuration.

### Changed

- Signal, modulation, and numerical spectrum readings are smoother and
  refresh at a slower cadence than the plots.
- The Start button receives keyboard focus on launch.
- The project source is released under **GPL-3.0-or-later**. Release
  AppImages include the license text.
- [Receiver.md](Receiver.md) documents the DSP and receiver filter paths.
  [CodingStyle.md](CodingStyle.md) describes the project’s coding style.

## v0.0.3 · 2026-12-06

### Added

- Record RTL-SDR IQ from the GUI with **Start capture** and **Stop capture**.
  The analyzer writes a timestamped CU8 file and a metadata sidecar in the
  current directory. The capture can be opened directly for replay.
- The measurements table shows all four 4FSK tone deviations and the
  difference between the centers of the inner and outer tone pairs.
- Configure the FFT size and window for the spectrum and waterfall in
  `receiver.ini`. The README explains when to use each window.

### Changed

- The spectrum FFT uses AVX on supported x86 systems, with a scalar
  fallback.
- Measurements and replay information use compact tables. Talker Alias
  appears beside the source radio ID, and the 4FSK eye is always shown.
- Plot labels have more space around them. AppImage filenames include the
  release version.
- The repository includes the IQ and expected results used by the
  standalone regression tests.

### Fixed

- Elapsed time resets when sync measurement begins and holds when it
  stops. Channel SNR updates only while the sync status is measuring and
  holds the last valid value during pauses.

## v0.0.2 · 2026-12-04

### Added

- Automatic RTL-SDR power calibration. Enter a known input level and let the
  analyzer measure every supported RF gain at the selected IF gain. Valid
  corrections are saved per device, channel, and receiver configuration.
- Manual power calibration with optional RF and IF gain matching. Matching
  corrections enable dBm for channel power and dBm/Hz for spectrum and
  waterfall readings. New raw IQ captures record the applied gains for
  calibration matching during replay.
- Talker Alias decoding for both timeslots. The GUI shows the complete alias
  below the source radio ID when it can identify the sender.

### Changed

- The GUI offers the tuner-reported RF gain steps and the attainable total
  IF gain settings on E4000 tuners.
- The README explains the analyzer's measurements, units, and calibration
  procedure.

### Fixed

- Individual voice calls show the destination radio ID in the slot display
  and slot-state CSV. Group calls continue to show the talkgroup.

## v0.0.1

- Initial release of the DMR 4FSK analyzer, replay tools, and Linux AppImage.
