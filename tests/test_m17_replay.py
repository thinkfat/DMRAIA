import cmath
import csv
import math
import struct
import subprocess
import sys
import tempfile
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


def write_iq(path, rate, frame, inverted=False):
    symbols = [0] * 96 + [3, -3] * 96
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

        (root / "silence.cf32").write_bytes(bytes(48000 * 8))
        rows, summary = replay(cli, root, "silence", "--channel-rate", "48000")
        assert not rows and "m17_lsf=0 m17_lsf_bad_crc=0" in summary, (summary, rows)


if __name__ == "__main__":
    main(sys.argv[1])
