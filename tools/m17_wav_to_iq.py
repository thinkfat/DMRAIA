#!/usr/bin/env python3
"""Generate synthetic 48 kS/s M17 IQ for receiver tests."""

import argparse
import ctypes
import ctypes.util
import hashlib
import math
from pathlib import Path

import numpy as np
from scipy.io import wavfile
from scipy.signal import resample_poly

IQ_RATE = 48000
VOICE_RATE = 8000
SAMPLES_PER_SYMBOL = 10
SYMBOLS_PER_FRAME = 192
CODEC2_MODE_3200 = 0
CALLSIGN_ALPHABET = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-/."
DIBIT_LEVELS = np.array([1, 3, -1, -3], dtype=np.int8)

# M17 2.2.0, sections 1.4 and 2.4 and appendices B, E and F.
LSF_SYNC = bytes.fromhex("55f7")
STREAM_SYNC = bytes.fromhex("ff5d")
EOT = bytes.fromhex("555d") * 24
RANDOMIZER = np.unpackbits(np.frombuffer(bytes.fromhex(
    "d6b5e23082ff8462ba4e9690d898dd5d0cc85243911df86"
    "e682f35da14eacd76198dd580d133871357182d2978c3"
), dtype=np.uint8))
PUNCTURE_LSF = np.array([1] + [1, 0, 1, 1] * 15, dtype=bool)
PUNCTURE_STREAM = np.array([1] * 11 + [0], dtype=bool)
BIT_INDEX = np.arange(368)
INTERLEAVE = (45 * BIT_INDEX + 92 * BIT_INDEX**2) % 368


def callsign_address(text, destination=False):
    if not text.isascii():
        raise ValueError(f"Invalid M17 address {text!r}")
    text = text.upper()
    if destination and text == "@ALL":
        return bytes.fromhex("ffffffffffff")
    hashed = destination and text.startswith("#")
    payload = text[1:] if hashed else text
    if (not payload.strip() or len(payload) > (8 if hashed else 9)
            or any(char not in CALLSIGN_ALPHABET for char in payload)):
        raise ValueError(f"Invalid M17 address {text!r}")
    value = sum(
        CALLSIGN_ALPHABET.index(char) * 40**place
        for place, char in enumerate(payload)
    )
    return (value + (40**9 if hashed else 0)).to_bytes(6, "big")


def crc16(data):
    remainder = 0xFFFF
    for byte in data:
        remainder ^= byte << 8
        for _ in range(8):
            polynomial = 0x5935 if remainder & 0x8000 else 0
            remainder = ((remainder << 1) ^ polynomial) & 0xFFFF
    return remainder


def voice_lsf(source, destination):
    # TYPE 0x0005 selects an unencrypted voice stream on CAN 0.
    fields = (callsign_address(destination, destination=True)
              + callsign_address(source) + b"\x00\x05" + bytes(14))
    return fields + crc16(fields).to_bytes(2, "big")


def convolutional_encode(data, puncture):
    bits = np.unpackbits(np.frombuffer(data + b"\x00", dtype=np.uint8))[:-4]
    coded = np.empty(2 * bits.size, dtype=np.uint8)
    register = 0
    for i, bit in enumerate(bits):
        register = ((register << 1) | int(bit)) & 0x1F
        coded[2 * i] = (register & 0x19).bit_count() & 1
        coded[2 * i + 1] = (register & 0x17).bit_count() & 1
    return coded[puncture[np.arange(coded.size) % puncture.size]]


def golay_encode(word):
    remainder = word << 11
    for bit in range(11, -1, -1):
        if remainder & (1 << (bit + 11)):
            remainder ^= 0xC75 << bit
    code = (word << 11) | remainder
    return (code << 1) | (code.bit_count() & 1)


def frame_symbols(sync, bits):
    interleaved = np.empty(368, dtype=np.uint8)
    interleaved[INTERLEAVE] = bits
    return dibit_symbols(sync + np.packbits(interleaved ^ RANDOMIZER).tobytes())


def dibit_symbols(data):
    octets = np.frombuffer(data, dtype=np.uint8)
    dibits = ((octets[:, None] >> np.array([6, 4, 2, 0])) & 3).ravel()
    return DIBIT_LEVELS[dibits]


def stream_symbols(lsf, payload, index, final):
    lich_index = index % 6
    lich = lsf[5 * lich_index:5 * (lich_index + 1)] + bytes([lich_index << 5])
    value = int.from_bytes(lich, "big")
    coded_lich = b"".join(
        golay_encode((value >> shift) & 0xFFF).to_bytes(3, "big")
        for shift in (36, 24, 12, 0)
    )
    number = (index & 0x7FFF) | (0x8000 if final else 0)
    coded_payload = convolutional_encode(
        number.to_bytes(2, "big") + payload, PUNCTURE_STREAM
    )
    bits = np.concatenate((
        np.unpackbits(np.frombuffer(coded_lich, dtype=np.uint8)), coded_payload
    ))
    return frame_symbols(STREAM_SYNC, bits)


def transmission_symbols(lsf, payloads):
    frames = [
        dibit_symbols(b"\x77" * (SYMBOLS_PER_FRAME // 4)),
        frame_symbols(LSF_SYNC, convolutional_encode(lsf, PUNCTURE_LSF)),
    ]
    frames.extend(
        stream_symbols(lsf, payload, i, i == len(payloads) - 1)
        for i, payload in enumerate(payloads)
    )
    frames.append(dibit_symbols(EOT))
    return np.concatenate(frames)


def rrc_taps():
    # Eight symbol periods, with the removable singularities evaluated exactly.
    alpha = .5
    t = np.arange(-40, 41) / SAMPLES_PER_SYMBOL
    center = t == 0
    singular = np.abs(4 * alpha * t) == 1
    regular = ~(center | singular)
    taps = np.empty_like(t)
    angle = np.pi * t[regular]
    taps[regular] = (
        np.sin((1 - alpha) * angle)
        + 4 * alpha * t[regular] * np.cos((1 + alpha) * angle)
    ) / (angle * (1 - (4 * alpha * t[regular])**2))
    taps[center] = 1 - alpha + 4 * alpha / np.pi
    taps[singular] = alpha / np.sqrt(2) * (
        (1 + 2 / np.pi) * np.sin(np.pi / (4 * alpha))
        + (1 - 2 / np.pi) * np.cos(np.pi / (4 * alpha))
    )
    return taps * np.sqrt(SAMPLES_PER_SYMBOL / np.dot(taps, taps))


def shaped_deviation(symbols):
    impulses = np.zeros((symbols.size - 1) * SAMPLES_PER_SYMBOL + 1)
    impulses[::SAMPLES_PER_SYMBOL] = 800 * symbols.astype(np.float64)
    return np.convolve(impulses, rrc_taps())


def read_mono_wav(path, rate, require_mono=False):
    input_rate, data = wavfile.read(path)
    if data.size == 0:
        raise ValueError("The WAV file has no samples")
    if require_mono and data.ndim != 1 and data.shape[1] != 1:
        raise ValueError("A discriminator WAV must be mono")
    if data.dtype.kind in "ui":
        scale = 2 ** (data.dtype.itemsize * 8 - 1)
        data = data.astype(np.float64) / scale
        if data.dtype.kind == "u":
            data -= 1
    else:
        data = data.astype(np.float64)
    if data.ndim == 2:
        data = data.mean(axis=1)
    if not np.all(np.isfinite(data)):
        raise ValueError("The WAV contains non-finite samples")
    if rate == input_rate:
        return data
    divisor = math.gcd(rate, input_rate)
    return resample_poly(data, rate // divisor, input_rate // divisor)


def codec2_payloads(samples, library_path):
    library_path = library_path or ctypes.util.find_library("codec2")
    if not library_path:
        raise ValueError("Install libcodec2 or pass --codec2-library PATH")
    codec = ctypes.CDLL(library_path)
    codec.codec2_create.argtypes = [ctypes.c_int]
    codec.codec2_create.restype = ctypes.c_void_p
    codec.codec2_destroy.argtypes = [ctypes.c_void_p]
    codec.codec2_destroy.restype = None
    codec.codec2_samples_per_frame.argtypes = [ctypes.c_void_p]
    codec.codec2_samples_per_frame.restype = ctypes.c_int
    codec.codec2_bits_per_frame.argtypes = [ctypes.c_void_p]
    codec.codec2_bits_per_frame.restype = ctypes.c_int
    codec.codec2_encode.argtypes = [
        ctypes.c_void_p, ctypes.POINTER(ctypes.c_ubyte),
        ctypes.POINTER(ctypes.c_short),
    ]
    codec.codec2_encode.restype = None
    state = codec.codec2_create(CODEC2_MODE_3200)
    if not state:
        raise ValueError("The Codec 2 library does not support 3200 bit/s")
    try:
        frame_samples = codec.codec2_samples_per_frame(state)
        if frame_samples != 160 or codec.codec2_bits_per_frame(state) != 64:
            raise ValueError("Unexpected Codec 2 3200 frame format")
        pcm = np.rint(np.clip(samples * 32768, -32768, 32767)).astype(np.int16)
        pcm = np.pad(pcm, (0, (-pcm.size) % (2 * frame_samples)))
        encoded = (ctypes.c_ubyte * 8)()
        frames = []
        for frame in pcm.reshape(-1, frame_samples):
            codec.codec2_encode(
                state,
                encoded,
                frame.ctypes.data_as(ctypes.POINTER(ctypes.c_short)),
            )
            frames.append(bytes(encoded))
        return [frames[i] + frames[i + 1] for i in range(0, len(frames), 2)]
    finally:
        codec.codec2_destroy(state)


def fm_iq(deviation, offset, amplitude, padding, noise_dbfs, seed):
    frequency = deviation + offset
    if not np.all(np.abs(frequency) < IQ_RATE / 2):
        raise ValueError("Frequency exceeds the 48 kS/s Nyquist band")
    phase = np.cumsum(frequency) * (2 * np.pi / IQ_RATE)
    iq = np.pad(amplitude * np.exp(1j * phase), padding)
    if noise_dbfs is not None:
        rng = np.random.default_rng(seed)
        sigma = 10 ** (noise_dbfs / 20) / np.sqrt(2)
        real_noise = rng.standard_normal(iq.size)
        imag_noise = rng.standard_normal(iq.size)
        iq += sigma * (real_noise + 1j * imag_noise)
    return iq.astype("<c8")


def parser():
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("wav", type=Path)
    args.add_argument("iq", type=Path, help="output CF32 file")
    args.add_argument("--mode", choices=("voice", "baseband"), default="voice")
    args.add_argument("--source", help="voice mode source callsign (required)")
    args.add_argument("--destination", help="destination callsign (default @ALL)")
    args.add_argument("--codec2-library", help="path to the Codec 2 library")
    args.add_argument("--hz-per-full-scale", type=float,
                      help="discriminator WAV deviation scale in baseband mode")
    args.add_argument("--offset-hz", type=float, default=0,
                      help="carrier offset relative to IQ center")
    args.add_argument("--amplitude", type=float, default=.5,
                      help="unit-relative RF amplitude before adding noise")
    args.add_argument("--padding-ms", type=int, default=50,
                      help="idle duration before and after the transmission")
    args.add_argument("--noise-dbfs", type=float, help="AWGN power in dBFS")
    args.add_argument("--seed", type=int, default=17, help="noise seed")
    return args


def generate(args):
    if not 0 < args.amplitude <= 1 or args.padding_ms < 0 or args.seed < 0:
        raise ValueError("Amplitude must be in (0, 1], padding and seed >= 0")
    if not math.isfinite(args.offset_hz):
        raise ValueError("The frequency offset must be finite")
    if args.noise_dbfs is not None and not -300 <= args.noise_dbfs <= 0:
        raise ValueError("The noise power must be between -300 and 0 dBFS")
    info = {"protocol": "m17", "format": "cf32", "input_profile": "channel",
            "sample_rate": IQ_RATE, "wav_mode": args.mode, "seed": args.seed,
            "carrier_offset_hz": args.offset_hz, "amplitude": args.amplitude,
            "padding_ms": args.padding_ms, "noise_dbfs": args.noise_dbfs}
    if args.mode == "voice":
        if not args.source or args.hz_per_full_scale is not None:
            raise ValueError("Voice mode requires --source and a speech WAV")
        destination = "@ALL" if args.destination is None else args.destination
        lsf = voice_lsf(args.source, destination)
        speech = read_mono_wav(args.wav, VOICE_RATE)
        payloads = codec2_payloads(speech, args.codec2_library)
        symbols = transmission_symbols(lsf, payloads)
        deviation = shaped_deviation(symbols)
        info.update(
            source=args.source.upper(),
            destination=destination.upper(),
            lsf_hex=lsf.hex(),
            stream_frames=len(payloads),
            symbols=symbols.size,
            payload_sha256=hashlib.sha256(b"".join(payloads)).hexdigest(),
        )
    else:
        scale = args.hz_per_full_scale
        if scale is None or not math.isfinite(scale) or scale <= 0:
            raise ValueError("Baseband mode requires --hz-per-full-scale > 0")
        if any(value is not None for value in
               (args.source, args.destination, args.codec2_library)):
            raise ValueError("Callsign and Codec 2 options apply to voice mode")
        deviation = read_mono_wav(args.wav, IQ_RATE, require_mono=True) * scale
        info["hz_per_full_scale"] = scale
    iq = fm_iq(deviation, args.offset_hz, args.amplitude,
               args.padding_ms * IQ_RATE // 1000, args.noise_dbfs, args.seed)
    info.update(samples=iq.size, iq_sha256=hashlib.sha256(iq).hexdigest())
    return iq, info


def write_fixture(path, iq, info):
    sidecar = path.with_name(path.name + ".txt")
    # Exclusive creation protects existing fixtures.
    output = path.open("xb")
    sidecar_created = False
    try:
        with output, sidecar.open("x", encoding="utf-8", newline="\n") as meta:
            sidecar_created = True
            iq.tofile(output)
            for key, value in info.items():
                if value is not None:
                    meta.write(f"{key}={value}\n")
    except BaseException:
        path.unlink()
        if sidecar_created:
            sidecar.unlink()
        raise


def main():
    options = parser()
    args = options.parse_args()
    try:
        iq, info = generate(args)
        write_fixture(args.iq, iq, info)
    except (OSError, ValueError, AttributeError) as error:
        options.error(str(error))


if __name__ == "__main__":
    main()
