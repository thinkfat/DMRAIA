# Receiver architecture

The DMR Air Interface Analyzer accepts live RTL-SDR samples or an IQ
recording. Raw IQ passes through a software channelizer. The resulting
64 kS/s channel IQ feeds FM demodulation, while a parallel IQ path
feeds spectrum measurements. Symbol timing and burst decoding both
operate on the resulting 48 kS/s signal clock. The GUI and CLI share
these DSP blocks and differ in scheduling and output.

## Signal paths

```mermaid
flowchart TD
    USB["RTL-SDR USB input and ring"] -->|"CU8 at receiver rate"| INPUT["Raw IQ input and normalization"]
    RAW["Raw IQ replay"] -->|"CU8 or CF32 at recorded rate"| INPUT
    USB -.-> RCAP["Raw IQ capture · CU8"]
    INPUT --> MIX["Digital mixer and FIR resampling"]
    MIX -->|"narrow IQ · 64 kS/s"| CH["Channel IQ"]
    MIX -->|"wide IQ · 64 kS/s"| SPEC["IQ resampling and spectrum analysis"]
    PRE["Channel IQ replay · CF32"] -->|"64 kS/s"| CH
    CH -.-> CCAP["Channel IQ capture · CF32 · live input only"]
    CH -->|"activity input and spectrum fallback"| SPEC
    CH --> FM["FM discriminator and aligned power"]
    FM -->|"frequency in Hz and power · 48 kS/s"| TIMING["Symbol timing and sync"]
    FM -->|"continuous frequency in Hz · 48 kS/s"| VOICE["Burst and voice decoder"]
    SPEC --> SNAP["Display snapshot"]
    TIMING -->|"verified symbols and eye traces"| MOD["4FSK modulation measurements"]
    MOD --> SNAP
    VOICE -->|"burst events"| SLOTS["Timeslot state and Link Control"]
    SLOTS --> SNAP
    VOICE -->|"voice frames"| PCM["Optional audio decoder · 8 kHz PCM"]
```

| Stream | Rate | Representation and use |
| --- | --- | --- |
| Raw IQ | 225,001–300,000 or 900,001–3,200,000 complex samples/s | RTL-SDR supplies interleaved unsigned I/Q bytes. Raw replay also accepts interleaved little-endian float32 I/Q. |
| Channel IQ | 64 kS/s | Centered complex baseband in interleaved float32. Feeds the FM path and the spectrum activity detector. |
| Wide IQ | 64 kS/s | Centered complex baseband with a wider passband. Supplies adjacent-channel information and shares the channel IQ clock and group delay. |
| Spectrum IQ | 48 kS/s | Complex samples for the FFT and a synchronized channel IQ stream for activity detection. |
| Discriminator and power | 48 kS/s | Paired real float32 streams. Frequency is in Hz and power is linear relative to the digital IQ scale. |
| Symbol decisions | 4,800 symbols/s nominal | Real frequency samples in Hz at the recovered symbol phase. The measurement stream advances only while timing is valid. |
| Decoded audio | 8 kHz per channel | Signed 16-bit PCM from an optional decoder plugin. |

## Input and channelization

[RtlInput](src/rtl_input.cpp) opens the selected RTL-SDR, sets its
sample rate, frequency correction and gains, and reads asynchronously
through `librtlsdr`. The USB callback puts whole I/Q pairs into a
preallocated ring that holds 524,288 pairs. A USB error or ring overrun
ends the receive stream with an error after the queued data is consumed.
The overrun counter describes losses at this ring. The hardware stream
has no sample counter for detecting losses before the callback.

The raw input path converts each CU8 component using
`(value - 127.5) / 128`. [RawFrontend](src/raw_frontend.cpp) then
multiplies IQ by a complex oscillator to center the selected channel.
The tuner is set to the channel frequency plus the configured tuner
offset, so the digital mixer uses that same signed offset to move the
channel back to DC. The offset also keeps the receiver's DC component
away from the channel when the offset is chosen outside the passband.

`RawFrontend` applies two Hamming-windowed low-pass FIRs. The narrow
filter has a configurable full bandwidth of 6–16 kHz, defaults to
12 kHz, and uses a 2.5 kHz transition width. The wide filter has a
21 kHz cutoff and a 4 kHz transition width. Integer decimation serves
rates that divide down exactly to 64 kS/s. Fractional-delay FIR phases
serve the other rates. Both branches share output sample instants and
the delay of the longer channel filter. Filter history, mixer phase
and resampling phase carry across input blocks.

A centered 64 kS/s Channel IQ file enters immediately after the
channelizer. It supplies the narrow branch, which is also the spectrum
source for that replay. The CLI can accept a separate synchronized
wide stream with `--wide-iq`. See [IQ inputs and CLI replay](README.md#iq-inputs-and-cli-replay)
for file formats and command examples.

## Spectrum and power

[IQResampler and Spectrum](src/spectrum.cpp) use 3:4 polyphase IQ
resampling to reach 48 kS/s. A narrowband mean-power check marks FFT
windows as active. When wide IQ is available, the FFT uses that stream
and the narrow stream still controls the activity check. The default
FFT uses 4,096 points, a Hann window, and 50% overlap. It normalizes
squared FFT magnitudes by the sample rate and the window energy.

The spectrum display averages up to 12 active windows in linear power
and publishes every second active window. The waterfall adds a row
every other FFT window, including during idle periods. It retains
235 rows of 512 frequency columns. At the default FFT size, successive
rows are about 85.33 ms apart.

Integrated channel power covers the central 12.5 kHz. The wide path
also supplies occupied bandwidth, adjacent-channel power, and a noise
density estimate from frequency regions outside those adjacent
channels. The GUI uses a matching calibration offset to present power
in dBm and density in dBm/Hz. The underlying trigger and DSP still use
the digital IQ scale. See [Spectrum and RF power](README.md#spectrum-and-rf-power)
and [Power calibration](README.md#power-calibration) for measurement definitions.

## FM demodulation and symbol timing

[ChannelFrontend](src/frontend.cpp) forms the complex product of each
IQ sample and the conjugate of the previous sample. It converts the
product phase to frequency in Hz using the 64 kS/s input clock, and
computes power as `I² + Q²`. A 3:4 polyphase resampler converts both real
streams to 48 kS/s. The frequency stream passes through a 101-tap
root-raised-cosine matched filter with roll-off 0.2. The power stream
is delayed by 50 samples to match the filter's group delay. The CLI
option `--rrc-bypass` and **Reception → Bypass RRC filter** in the GUI
skip the matched filter and that power delay. During live reception the
GUI applies the change at a channel block boundary. Symbol measurements
and burst decoding reacquire sync on the new path. Both IQ capture points
are upstream of the switch. Set the option before starting a replay.

[Analyzer](native/analyzer.cpp) groups the aligned inputs in
ten-sample frames at the nominal DMR symbol rate. Its RF gate uses
hysteresis and requires consecutive above- or below-threshold frames
to change state. Within an active segment it correlates against known
24-symbol sync patterns, acquires a sampling phase, and verifies or
recovers lock as new evidence arrives. Valid timing supplies frequency
decisions and two-symbol eye traces to [Modulation](src/modulation.cpp).
This block fits carrier offset and tone deviations from the verified
symbols and prepares the histogram and eye density. The GUI averages the
tone markers over recent valid fits. The **Measurements** table applies a
two-second exponential average to the modulation fits, sync correlation,
and SNR. It refreshes these readings at up to four updates per second.

The timing path estimates Channel SNR from the aligned power during
signal and noise intervals. This uses a separate estimate from the
spectrum noise density. The GUI updates Channel SNR while sync reports
**Sync locked · measuring** and holds the last valid value during
pauses.

## Burst events, slot state, and audio

[The burst decoder](native/voice/decoder.cpp) receives the continuous
48 kS/s frequency stream from the selected RRC path. It keeps its own
sync search, burst timing, symbol slicer and slot assignment. The measurement
analyzer's verified symbols and RF gate are separate from this decoder.
The decoder produces timestamped events on the 48 kS/s clock.
[SlotState](src/slot_state.cpp) consumes these events to track call
state, source and destination IDs, and Talker Alias for both timeslots.

For audio, the decoder assembles 72-bit voice frames and passes them
through the [decoder plugin ABI](include/dmr/audio_decoder_plugin.h).
Each accepted audio frame yields 160 mono PCM samples at 8 kHz.
The GUI sends selected PCM through a bounded queue to Qt Multimedia.
Slot selection affects playback routing, while both slots continue to
produce reception state. Burst events and measurements are available
with or without an audio plugin. See [Optional audio decoders](README.md#optional-audio-decoders).

## Scheduling and capture

The GUI uses separate workers with one owner per DSP stage. Ordered
handoffs hold up to four waiting blocks and block the producer when
full. The plot worker uses a single pending job, which can be replaced
by a newer one. This lets the GUI skip intermediate drawings while
processing the signal in order. The CLI calls the same DSP blocks
in its processing loop and also uses the USB reader thread for live input.

| GUI thread | Work and handoff |
| --- | --- |
| `dmr-usb` | On live input, places receiver bytes in the USB ring. |
| `dmr-rf` | Reads the ring or file, normalizes raw bytes, runs the channelizer, and sends 64 kS/s IQ blocks. |
| `dmr-channel` | Computes spectrum and waterfall, then sends aligned 48 kS/s frequency and power blocks. |
| `dmr-timing` | Updates sync, SNR and modulation measurements, then passes continuous frequency onward for decoding. |
| `dmr-voice` | Updates slot state, queues PCM, and adds slot metadata to display jobs. |
| `dmr-plots` | Builds the plot buffers and publishes an immutable snapshot for the GUI thread. |

The GUI assembles a display job at the configured interval, which is
80 ms of signal time by default and aligns with block boundaries.
At replay EOF the workers drain and publish a final snapshot. File
replay consumes complete I/Q pairs and adds no tail padding. A live
retune starts a new reception segment with fresh timing and slot state.
See [Session](gui/session.cpp) and [DspStage](gui/dsp_stage.hpp).

During live capture the GUI writes samples on the receiver thread.
**Raw IQ** writes the original CU8 bytes before normalization.
**Channel IQ** writes the 64 kS/s narrow I/Q immediately after
channelization and before FM demodulation. The sidecar identifies the
profile and records the relevant receiver settings. The GUI uses it
to select the replay path when the capture is opened. Capture starts
with a fresh USB buffer and channelizer history. The GUI locks
frequency, bandwidth, and gains while recording. The CLI
`--record-iq` records the raw input.
