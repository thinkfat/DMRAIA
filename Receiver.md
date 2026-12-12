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
    M17IQ["M17 Channel IQ replay · 48 kS/s"] --> FM
    M17IQ --> SPEC
    CH -.-> CCAP["Channel IQ capture · CF32 · live input only"]
    CH -->|"activity input and spectrum fallback"| SPEC
    CH --> FM["FM discriminator and power"]
    FM -->|"frequency and power · 48 kS/s"| FILTER["Receive filter · RRC, RC or bypass"]
    FILTER -->|"DMR"| TIMING["DMR symbol timing and sync"]
    FILTER -->|"DMR"| VOICE["DMR burst and voice decoder"]
    FILTER -->|"M17"| M17["M17 frame sync and decoding"]
    M17 -->|"verified symbols and eye traces"| MOD
    M17 -->|"frame status and error counters"| SNAP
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
| Channel IQ | 64 kS/s, or native M17 replay at 48 kS/s | Centered complex baseband in interleaved float32. Feeds the FM path and the spectrum activity detector. |
| Wide IQ | 64 kS/s | Centered complex baseband with a wider passband. Supplies adjacent-channel information and shares the channel IQ clock and group delay. |
| Spectrum IQ | 48 kS/s | Complex samples for the FFT and a synchronized channel IQ stream for activity detection. |
| Discriminator and power | 48 kS/s | Paired real float32 streams. Frequency is in Hz and power is linear relative to the digital IQ scale. |
| Symbol decisions | 4,800 symbols/s nominal | Real frequency samples in Hz at the recovered symbol phase. The measurement stream advances only while timing is valid. |
| Decoded audio | 8 kHz per channel | Signed 16-bit PCM from an optional decoder plugin. M17 plays mono speech on both channels. |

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
channels. The GUI smooths the numbers below the spectrum over active FFT
updates with a two-second exponential time constant. It publishes these
readings at up to four updates per second and holds them when the FFT
gate is closed. The GUI uses a matching calibration offset to present power
in dBm and density in dBm/Hz. The underlying trigger and DSP still use
the digital IQ scale. See [Spectrum and RF power](README.md#spectrum-and-rf-power)
and [Power calibration](README.md#power-calibration) for measurement definitions.
The OBW99 readout clears when an active FFT measurement is noise-limited.
The next valid OBW99 value starts a fresh average.

## FM demodulation and RRC pulse shaping

[ChannelFrontend](src/frontend.cpp) forms the complex product of each
IQ sample and the conjugate of the previous sample. It converts the
product phase to frequency in Hz using the 64 kS/s input clock, and
computes power as `I² + Q²`. A 3:4 polyphase resampler converts both real
streams to 48 kS/s, giving ten samples per DMR symbol.

### Transmit pulse and receive matched filter

DMR maps each dibit to one of four nominal deviations from the carrier
frequency. The levels are −1,944, −648, +648, and +1,944 Hz. At 4,800
symbols/s, the transmitter feeds scaled impulses into a root-raised-cosine
(RRC) filter every 208.33 µs. The overlapping pulses form a continuous
frequency command for the FM modulator, which integrates it into carrier
phase. This shapes the transitions between symbols and limits the
transmitted spectrum. With roll-off 0.2, the ideal response of the
frequency command is flat through 1,920 Hz and rolls off to zero at
2,880 Hz. These are baseband modulation frequencies. The four nominal
deviations describe instantaneous carrier frequency at the symbol
decisions of the ideal matched path.
[ETSI TS 102 361-1, §10.2.2](https://www.etsi.org/deliver/etsi_ts/102300_102399/10236101/02.07.01_60/ts_10236101v020701p.pdf#page=113)

The transmit and receive RRC filters each supply the square root of the
same raised-cosine magnitude response. Their cascade has the full
raised-cosine response. In the ideal cascade, each pulse peaks at its
own decision instant and crosses zero at the other symbol instants.
Neighboring pulses still overlap between decisions. Depending on the
symbol sequence, the waveform can overshoot the outer decision levels.
A sampling phase error lets energy from neighboring symbols leak into
the current decision, an effect called intersymbol interference (ISI).
The receive RRC also attenuates noise outside its baseband passband.
[Pulse shaping and matched filtering](https://www.ee.iitm.ac.in/uday/notes/wsd/pulse.html)

By default, the analyzer applies a symmetric 101-tap RRC filter with roll-off 0.2 to
the **demodulated frequency** at 48 kS/s. Its group delay is 50 samples,
or five symbols (about 1.04 ms). The linear power stream has a matching
50-sample delay, so the timing stage compares each frequency sample
with power from the same part of the burst. The finite FIR, the RF and
baseband paths, and residual timing error determine how closely the
real signal approaches the ideal zero crossings.
[ChannelFrontend](src/frontend.cpp) · [FIR coefficients](src/taps.hpp)

### Raised cosine (0.5) and bypass

The **Reception → Receive filter** menu offers **Root raised cosine (0.2)**,
**Raised cosine (0.5)**, and **Bypass**. The CLI accepts `--rx-filter` with
`rrc-0.2`, `rc-0.5`, or `bypass`. The existing `--rrc-bypass` flag selects
the same bypass mode.

The RC option is a full raised-cosine FIR with roll-off 0.5. Its ideal
response is flat to 1,200 Hz, reaches half amplitude at 2,400 Hz, and
rolls off to zero at 3,600 Hz. The analyzer samples the symmetric impulse
response at 48 kS/s, truncates it to 101 taps, and normalizes it to unity
gain at DC to preserve the scale of the frequency deviations. The delay
and power alignment are the same as for the RRC filter.
[Filter implementation](src/frontend.cpp) · [Raised-cosine pulse](https://www.ee.iitm.ac.in/uday/notes/wsd/pulse.html)

In bypass mode, the timing analyzer receives the resampled discriminator
output and its original power stream. The burst and voice decoder receives
the same frequency stream. The IQ channel filter and the 3:4 resampler
remain in the signal path. Spectrum, waterfall and both IQ capture points
branch off before the selected receive filter.

| What to compare | Effect of bypassing the receive RRC |
| --- | --- |
| 4FSK eye | Steeper frequency transitions can produce sharper crossings and a wider-looking eye. The timing loop estimates the sampling phase again for the selected path. Eye width describes timing margin. The vertical spread of the four levels at the decision instant describes how cleanly the symbols separate. |
| Histogram and modulation measurements | The four tone clusters, fitted deviations, asymmetry and RMS can change because they use symbol samples from the selected path. With a matching transmit RRC, bypass removes the receive half of the Nyquist response and may increase ISI and noise. With a different transmit pulse, the extra receive RRC can itself increase ISI. |
| Synchronization and decoding | The sync search and symbol slicer operate on the selected waveform. Compare sync correlation and reliable burst decoding as well as RMS. RMS describes deviation from fitted symbol levels. A direct bit-error measurement requires known transmitted bits. |

For example, the standard MMDVM repeater modem firmware shapes its
external transmitter's baseband with RRC at roll-off 0.2. The ADF7021
path in MMDVM_HS normally selects a full raised-cosine filter at
roll-off 0.5. The analyzer's receive RRC complements the first pulse
when the analog path preserves it. Applying receive RC to transmit RC
multiplies two full RC responses, so the resulting pulse generally has
intersymbol interference at the decision instants. Bypass preserves
the received pulse shape most directly. A reproducible comparison
replays the same IQ file in all three modes and compares **Relative RMS**,
tone spread and decoded bursts over the same synchronized interval.
[MMDVM transmit filter](https://github.com/g4klx/MMDVM/blob/master/DMRTX.cpp#L25-L29) · [MMDVM_HS ADF7021 configuration](https://github.com/juribeparada/MMDVM_HS/blob/master/ADF7021.cpp#L375-L381)

During live reception or IQ replay, filter changes take effect at a
channel block boundary. Symbol measurements and burst decoding reacquire
sync on the selected waveform. Switching to or from bypass also changes
the delay by five symbols. Live IQ capture continues through the switch,
and replay continues from its current position.
[Session](gui/session.cpp)

## Symbol timing and modulation measurements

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

For **Sync BER**, the analyzer makes four-level symbol decisions at the
accepted sync phase, using the offset and deviation fitted to the sync
word. It compares both bits of each received dibit with the known pattern
and averages over up to 64 accepted 48-bit sync words. Sync hits found
only after fallback smoothing do not enter the average. The GUI publishes
the result at the measurement table cadence and holds the last value when
measurement stops. The result estimates errors on recognized sync words.

The timing path estimates Channel SNR from the aligned power during
signal and noise intervals. This uses a separate estimate from the
spectrum noise density. The GUI updates Channel SNR while sync reports
**Sync locked · measuring** and holds the last valid value during
pauses.

### M17 timing and measurements

The M17 branch runs on the same 48 kS/s discriminator clock. Native
48 kS/s Channel IQ skips the rate conversion for both FM and spectral
analysis. The RRC receive filter has roll-off 0.5 and delays the
aligned power stream by its 50-sample group delay.

The receiver acquires on a Link Setup or BERT sync word following the
corresponding preamble. It can also join a stream at a strong stream
sync followed by a decodable payload and LICH chunk. It estimates sampling phase, frequency offset,
deviation and polarity, then looks for each following sync near its
expected position 40 ms later. This supplies symbol and eye samples to
the shared modulation estimator. Sync BER counts hard-decision errors
in accepted frame sync words. The receiver releases lock at an end
marker or after three consecutive missing syncs. The lost-frame
counter measures gaps confirmed by a subsequent sync while tracking.

The BERT path reverses randomization and interleaving and uses soft
Viterbi decoding. It acquires PRBS9 sequence alignment on 18 consecutive
matching bits. After acquisition it compares each decoded bit with the
local generator and reacquires if 25 of the last 128 bits are in error.
Missing frames advance the generator by 197 bits without adding to the
BER denominator. The LSF path verifies its own CRC before showing callsigns.
[M17 specification](https://spec.m17project.org/files/M17_spec.pdf#page=60)

### M17 voice and packet decoding

Stream frames contain a Golay-protected LICH chunk and a
convolutionally encoded payload. Six five-byte LICH chunks from the
same cycle reconstruct one LSF. The receiver checks the CRC of the
reconstructed LSF before using its addresses and TYPE. Stream audio
requires a verified TYPE that identifies an unencrypted voice mode.
A soft Viterbi metric screens payloads because stream payloads have
no per-frame CRC.

The Codec 2 plugin turns each 40 ms voice payload into 320 PCM samples.
The 3200-bit/s mode consumes both eight-byte halves as consecutive
20 ms codec frames. Voice+Data consumes the first half as 1600-bit/s
speech and shows the second half as data. The GUI feeds mono PCM to the
existing stereo playback path. The CLI writes duplicate stereo channels.

In packet mode, the receiver appends numbered 25-byte chunks in sequence.
The final frame specifies how many bytes to append, including the packet
CRC. A gap or inconsistent counter discards the assembly. For a complete
packet, the CRC covers the application protocol identifier and payload.
Valid SMS packets are displayed as text.
[M17 stream and packet formats](https://spec.m17project.org/files/M17_spec.pdf#page=23)

## Burst events, slot state, and audio

[The burst decoder](native/voice/decoder.cpp) receives the continuous
48 kS/s frequency stream from the selected receive filter. It keeps its own
sync search, burst timing, symbol slicer and slot assignment. The measurement
analyzer's verified symbols and RF gate are separate from this decoder.
The decoder produces timestamped events on the 48 kS/s clock.
[SlotState](src/slot_state.cpp) consumes these events to track call
state, source and destination IDs, and Talker Alias for both timeslots.

For audio, the decoder assembles 72-bit voice frames and passes them
through the [decoder plugin ABI](include/dmr/audio_decoder_plugin.h).
Each accepted audio frame yields 160 mono PCM samples at 8 kHz.
Plugins with the optional frame statistics entry point can also report
the number of observed bits and estimated errors. The burst decoder
combines these counts over the last 120 measured voice frames across
the received timeslots. The **Voice BER** reading holds during pauses.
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
| `dmr-timing` | In DMR mode, updates sync, SNR and modulation measurements, then passes frequency onward for decoding. In M17 mode, decodes link setup, stream, packet and BERT payloads, queues optional PCM, and sends jobs directly to the plot worker. |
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
