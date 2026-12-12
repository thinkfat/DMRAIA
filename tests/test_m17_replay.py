import cmath
import csv
import math
import struct
import subprocess
import sys
import tempfile
import wave
from pathlib import Path


# m17-conformance v0.1.0, lsf/encode/voice-basic and robust/lsf-bad-crc/crc-lsb.
VALID = (
    "55f7963d8b918bd7a44b9b0eeed09aa8e57d16c05c1d830fec6a6c2139d816f858"
    "f09d09d082f1368297f318eda9f822"
)
BAD_CRC = (
    "55f796bd8b918bd6a44b9b0eeed09aa8e57d16c01c1d830fec626c2139d816f858"
    "f09d09d282f1368297f718eda9f822"
)
LSF = "1202bccecaed00004b13d106000500000000000000000000000000009212"
# m17-conformance v0.1.0, bert/frame-encode/000, 001 and 002.
BERT = (
    "df55a2e0abbeae52151c869653c5150bbf377cd2b8105313aefc72905a531fe3e136"
    "84c0f7e6867e30db4d3876dc233a",
    "df554f83b7c36416337133caaa1f388f5d12b3b14905bb0001083440c44461ab742d"
    "68e16ab2e9286c80e6d478da51df",
    "df556047c2d43592feccab9387a0162c9965f5bd72a8a2063b6f7c6b0090912833"
    "bc65fbebc6559a7399ec45d9702cdc",
)


# Frame 001 with PRBS bit 85 flipped before FEC and one flipped sync bit.
BERT_ERROR = (
    "de554f83bfcb6416337133caaa1f388f5d12b3b14905bf0001083440c44461ab742c"
    "68e16ab2e9086c80e6d4789a51df"
)
# m17-conformance v0.1.0, stream/decode/voice-basic-lich0..5.
STREAM = (
    "ff5dd0a8d3b984ee84701f6dd45f1bfb5ebc01549eaa295cf96d490f4cb949e8967765ebbfde83f17780c816f27a26c4",
    "ff5d56f5c21083ff8c6aba4e96f0c098dd55049852539105f06c6e2f35d814eecd74198dd581d133071657182d2979c3",
    "ff5d07a9e9849df41965189b9508158a31720e3d1d832c5418db2cc50e9aafe7995b5ef9fe50a91d5328584c036badc8",
    "ff5dd0a9f2b884eecc783f4d941743ab5efc095c96a2315cf96d4b0f5cbb59ea107761edbfda8371f7014836537b26c5",
    "ff5dd6b5a23082ffc462ba4e9698d880dd5d0cd85043911dfa6c6c2f35da14ea4df6198dd500d133871356182d2978c3",
    "ff5da6a988849cf4516d389b95084582797a0e7d1783344c0ac92ac51c98b9e39ddb5cfdfed0a9195728d96c226a2cc9",
)
PACKET_LSF = (
    "55f7963422b08afe846adb0ecec0d8c0c57d14c05859d31ff87a6c2b39da16685de29d08d686d7b08693d79c2d2c78e3"
)
# packet/decode/sms-utf8 and robust/packet/bad-crc.
SMS = (
    "75ffa9ccfec3621d32baebea7d1d86c11324506b42cd98b7cbcc9f586b559a866f16ce092c816074a2e9b769a7135182",
    "75ff5c5d711299ee8a45866adcce5cca8d97ce8e575c06026e6ee58a004b835aefb0ff2cd644be5a83163badfd20d0e3",
)
BAD_PACKET = (
    "75ff818dc63fa869b0b24970a0920f83092e6c44f76ba2b4dbd9abd7a81f93ebe47c4a710148b0dd89e0447bb1ea3e99",
    "75ff9615c241cbceac1bf81eecf8faeccd5d18d856971d01e07c6f3930cb026a4df018087601f2b6e2b3f29985e8b96a",
)
MIXED_LSF = (
    "55f7b694ea30cafec52ada06c6c8f2c2d57d14d05c5dd11df87864a739de12684c629d88d684d7b08793d6986d2878e3"
)
# Voice+Data LSF and a final frame containing payload bytes 00 through 0f.
MIXED = (
    "ff5df1a9f298c4ae84503f4dd4175bbb5ef4195496b2314ee96d590f5cbd5bee9473656d3f5a877177814896f37a27c5"
)


def write_iq(path, rate, *frames, inverted=False, bert=False, preamble=True):
    preamble_symbols = [-3, 3] if bert else [3, -3]
    symbols = [0] * 96
    if preamble:
        symbols += preamble_symbols * 96
    for frame in frames:
        if frame is None:
            symbols.extend([0] * 192)
            continue
        for byte in bytes.fromhex(frame):
            for shift in (6, 4, 2, 0):
                symbols.append((1, 3, -1, -3)[(byte >> shift) & 3])
    symbols += [0] * 96
    phase = 0.0
    samples = bytearray()
    for i in range(len(symbols) * rate // 4800):
        symbol = symbols[i * 4800 // rate]
        hz = 350 + (-800 if inverted else 800) * symbol
        phase += 2 * math.pi * hz / rate
        iq = 0.5 * cmath.exp(1j * phase)
        samples += struct.pack("<ff", iq.real, iq.imag)
    path.write_bytes(samples)


def replay(cli, root, name, *options):
    iq = root / (name + ".cf32")
    events = root / (name + ".csv")
    result = subprocess.run(
        [cli, str(iq), "--protocol", "m17", "--events", str(events), *options],
        capture_output=True, text=True, check=True,
    )
    with events.open(newline="") as stream:
        return list(csv.DictReader(stream)), result.stdout


def main(cli):
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        for rate in (48000, 64000, 256000):
            name = str(rate)
            inverted = rate == 64000
            write_iq(root / (name + ".cf32"), rate, VALID, inverted=inverted)
            if rate == 256000:
                options = ("--raw-rate", str(rate), "--tuner-offset", "0")
            else:
                options = ("--channel-rate", str(rate))
            rows, summary = replay(cli, root, name, *options,
                                   "--block-size", "1,13,967,75")
            assert len(rows) == 1, (rate, summary, rows)
            row = rows[0]
            assert row["crc_ok"] == "1", row
            assert row["source"] == "N0CALL" and row["destination"] == "M17-M17 C", row
            assert row["type"] == "5" and row["lsf_hex"] == LSF, row
            assert row["inverted"] == str(int(inverted)), row
            assert abs(float(row["offset_hz"]) - 350) < 100, row

        write_iq(root / "bad.cf32", 48000, BAD_CRC)
        rows, summary = replay(cli, root, "bad", "--channel-rate", "48000")
        assert len(rows) == 1 and rows[0]["crc_ok"] == "0", (summary, rows)
        assert "m17_lsf=0 m17_lsf_bad_crc=1" in summary, summary
        for field in ("source", "destination", "type", "lsf_hex"):
            assert rows[0][field] == "", rows[0]

        cases = [
            (BERT, 0, 0),
            ((BERT[0], None, BERT[2]), 1, 0),
            ((BERT[0], BERT_ERROR, BERT[2]), 0, 1),
        ]
        for frames, lost, errors in cases:
            write_iq(root / "bert.cf32", 48000, *frames, bert=True)
            rows, summary = replay(cli, root, "bert", "--channel-rate", "48000")
            counters = dict(field.split("=") for field in summary.split())
            assert not rows and int(counters["m17_lost_frames"]) == lost, summary
            assert int(counters["m17_sync_bits"]) == (3 - lost) * 16, summary
            assert int(counters["m17_bert_bits"]) > (3 - lost) * 197 - 30, summary
            assert int(counters["m17_sync_errors"]) == errors, summary
            assert int(counters["m17_bert_errors"]) == errors, summary
            (root / "bert.csv").unlink()

        (root / "silence.cf32").write_bytes(bytes(48000 * 8))
        rows, summary = replay(cli, root, "silence", "--channel-rate", "48000")
        assert not rows and "m17_lsf=0 m17_lsf_bad_crc=0" in summary, (summary, rows)

        write_iq(root / "joined.cf32", 48000, *STREAM, preamble=False, inverted=True)
        rows, summary = replay(cli, root, "joined", "--channel-rate", "48000")
        assert len(rows) == 1 and rows[0]["frame"] == "lich", (summary, rows)
        assert rows[0]["crc_ok"] == "1" and rows[0]["lsf_hex"] == LSF, rows
        assert "m17_stream_frames=6" in summary, summary

        write_iq(root / "incomplete.cf32", 48000, *STREAM[:5], preamble=False)
        rows, summary = replay(cli, root, "incomplete", "--channel-rate", "48000")
        assert not rows and "m17_stream_frames=5" in summary, (summary, rows)

        for name, packet, counts in [
            ("sms", SMS, (1, 0)),
            ("bad_packet", BAD_PACKET, (0, 1)),
            ("missing_packet", (None, SMS[1]), (0, 0)),
        ]:
            write_iq(root / (name + ".cf32"), 48000, PACKET_LSF, *packet)
            rows, summary = replay(cli, root, name, "--channel-rate", "48000")
            assert len(rows) == 1 and rows[0]["crc_ok"] == "1", (summary, rows)
            ok, bad = counts
            assert f"m17_packets={ok} m17_packets_bad_crc={bad}" in summary, summary


def gui_replay(qt_test):
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        link = root / "link.cf32"
        bert = root / "bert.cf32"
        sms = root / "sms.cf32"
        bad_sms = root / "bad-sms.cf32"
        mixed = root / "mixed.cf32"
        write_iq(link, 48000, VALID, "ff5d" + VALID[4:], "555d" * 24)
        write_iq(bert, 48000, BERT[0], None, BERT[2], bert=True)
        write_iq(sms, 48000, PACKET_LSF, *SMS, "555d" * 24)
        write_iq(bad_sms, 48000, PACKET_LSF, *BAD_PACKET, "555d" * 24)
        write_iq(mixed, 48000, MIXED_LSF, MIXED, "555d" * 24)
        for iq in (link, bert, sms, bad_sms, mixed):
            iq.with_suffix(".cf32.txt").write_text(
                "format=cf32\ninput_profile=channel\nprotocol=m17\nsample_rate=48000\n"
            )
            subprocess.run([qt_test, "--m17", str(iq)], check=True)


def reference_pcm(mode, frames):
    import ctypes
    import ctypes.util

    library = ctypes.CDLL(ctypes.util.find_library("codec2"))
    library.codec2_create.argtypes = [ctypes.c_int]
    library.codec2_create.restype = ctypes.c_void_p
    library.codec2_decode.argtypes = [ctypes.c_void_p,
                                      ctypes.POINTER(ctypes.c_int16),
                                      ctypes.c_char_p]
    library.codec2_destroy.argtypes = [ctypes.c_void_p]
    samples = (ctypes.c_int16 * (160 if mode == "3200" else 320))()
    state = library.codec2_create(0 if mode == "3200" else 2)
    if not state:
        raise RuntimeError(f"Codec 2 mode {mode} unavailable")
    try:
        for i in range(0, len(frames), 8):
            library.codec2_decode(state, samples, frames[i:i + 8])
            sys.stdout.buffer.write(struct.pack(f"<{len(samples)}h", *samples))
    finally:
        library.codec2_destroy(state)


def audio_replay(cli):
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        voice_payloads = (bytes(range(16)) + bytes(16) + b"\xff" * 16) * 2
        for name, frames, count, mode, payloads in [
            ("voice", (VALID, *STREAM), 6 * 320, "3200", voice_payloads),
            ("mixed", (MIXED_LSF, MIXED), 320, "1600", bytes(range(8))),
        ]:
            write_iq(root / (name + ".cf32"), 48000, *frames)
            wav = root / (name + ".wav")
            _, summary = replay(cli, root, name, "--channel-rate", "48000",
                                "--wav", str(wav))
            with wave.open(str(wav), "rb") as audio:
                assert (audio.getnchannels(), audio.getsampwidth(),
                        audio.getframerate(), audio.getnframes()) == (2, 2, 8000, count), summary
                samples = struct.unpack(f"<{2 * count}h", audio.readframes(count))
                assert any(samples) and samples[::2] == samples[1::2], summary
            expected = subprocess.check_output(
                [sys.executable, __file__, "--reference-pcm", mode, payloads.hex()]
            )
            assert struct.pack(f"<{count}h", *samples[::2]) == expected, summary


if __name__ == "__main__":
    if sys.argv[1] == "--gui":
        gui_replay(sys.argv[2])
    elif sys.argv[1] == "--audio":
        audio_replay(sys.argv[2])
    elif sys.argv[1] == "--reference-pcm":
        reference_pcm(sys.argv[2], bytes.fromhex(sys.argv[3]))
    else:
        main(sys.argv[1])
