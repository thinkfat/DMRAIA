# Changelog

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
