"""Verify the level export on independently pulse-shaped 4FSK IQ."""

import cmath
import json
import math
import random
import statistics
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

from test_m17_replay import STREAM, VALID


def dibits(data):
    return [(1, 3, -1, -3)[(byte >> shift) & 3]
            for byte in bytes.fromhex(data) for shift in (6, 4, 2, 0)]


def dmr_symbols():
    rng = random.Random(17)
    sync = dibits("755fd7df75f7")
    symbols = []
    for _ in range(24):
        symbols.extend(rng.choices((-3, -1, 1, 3), k=60))
        symbols.extend(sync)
        symbols.extend(rng.choices((-3, -1, 1, 3), k=60))
    return symbols


def m17_symbols():
    frames = (VALID, *STREAM * 3, "555d" * 24)
    return [3, -3] * 96 + [symbol for frame in frames for symbol in dibits(frame)]


def root_cosine(t, alpha):
    if t == 0:
        return 1 + alpha * (4 / math.pi - 1)
    if math.isclose(abs(4 * alpha * t), 1):
        angle = math.pi / (4 * alpha)
        return alpha / math.sqrt(2) * (
            (1 + 2 / math.pi) * math.sin(angle)
            + (1 - 2 / math.pi) * math.cos(angle)
        )
    a = math.pi * t
    return (math.sin((1 - alpha) * a)
            + 4 * alpha * t * math.cos((1 + alpha) * a)) / (
                a * (1 - (4 * alpha * t) ** 2)
            )


def iq_file(path, protocol, gain, offset, symbols=None):
    rate = 192000
    sps = rate // 4800
    nominal, alpha, decimation, default_symbols = (
        (648, .2, 3, dmr_symbols()) if protocol == "dmr"
        else (800, .5, 4, m17_symbols())
    )
    if symbols is None:
        symbols = default_symbols
    half = 5 * sps
    pulse = [root_cosine(i / sps, alpha) for i in range(-half, half + 1)]
    scale = math.sqrt(sps / sum(tap * tap for tap in pulse))
    deviation = [0.] * (sps * len(symbols) + 2 * half)
    for i, symbol in enumerate(symbols):
        for n, tap in enumerate(pulse, i * sps):
            deviation[n] += gain * nominal * symbol * scale * tap
    phase = 0.
    with path.open("wb") as stream:
        stream.write(bytes(rate // decimation // 20 * 8))
        for i, hz in enumerate(deviation):
            phase += 2 * math.pi * (hz + offset) / rate
            if i % decimation == 0:
                iq = .5 * cmath.exp(1j * phase)
                stream.write(struct.pack("<ff", iq.real, iq.imag))


def replay(cli, root, protocol, gain, offset):
    iq = root / f'{protocol} "{gain}".cf32'
    iq_file(iq, protocol, gain, offset)
    rate = "64000" if protocol == "dmr" else "48000"
    outputs = []
    for i, blocks in enumerate(("4096", "1,13,967,75")):
        export = root / f"{protocol}-{gain}-{i}.jsonl"
        subprocess.run(
            [cli, str(iq), "--protocol", protocol, "--channel-rate", rate,
             "--events", str(export.with_suffix(".csv")),
             "--block-size", blocks, "--level-stats", str(export)],
            text=True, capture_output=True, check=True,
        )
        outputs.append(export.read_bytes())
    assert outputs[0] == outputs[1], (protocol, "block size dependence")
    meta, *windows = [json.loads(row) for row in outputs[0].splitlines()]
    assert (meta["schema_version"], meta["protocol"], meta["source"]) == (
        1, protocol, str(iq)
    )
    assert meta["signal_stage"] == "symbol_sample_hz"
    assert meta["input_rate"] == int(rate)
    assert all(row["accepted_symbols"] - row["first_accepted_symbol"] == 255
               and sum(level["count"] for level in row["levels"]) == 256
               for row in windows)
    fits = [row["fit"] for row in windows
            if row["classified"] and row["fit"]["gain"] is not None
            and all(not level["preliminary"] for level in row["levels"])]
    assert len(fits) >= 5, (protocol, len(fits), len(windows))
    actual_gain = statistics.median(fit["gain"] for fit in fits)
    actual_offset = statistics.median(fit["offset_hz"] for fit in fits)
    print(f"{protocol} expected gain={gain} offset={offset} Hz "
          f"measured gain={actual_gain:.6f} offset={actual_offset:.3f} Hz "
          f"({len(fits)} windows)", flush=True)
    assert abs(actual_gain - gain) <= .01, (protocol, actual_gain, gain)
    assert abs(actual_offset - offset) <= 10, (protocol, actual_offset, offset)
    if gain == 1:
        interrupted = root / f"{protocol}-interrupted.cf32"
        signal = iq.read_bytes()
        interrupted.write_bytes(signal + bytes(int(rate) * 8 // 4) + signal)
        export = root / f"{protocol}-interrupted.jsonl"
        subprocess.run(
            [cli, str(interrupted), "--protocol", protocol, "--channel-rate", rate,
             "--events", str(export.with_suffix(".csv")), "--level-stats",
             str(export), "--level-fit-mask", "6"],
            text=True, capture_output=True, check=True,
        )
        _, *rows = [json.loads(row) for row in export.read_text().splitlines()]
        assert any(a["segment"] != b["segment"] for a, b in zip(rows, rows[1:]))
        for a, b in zip(rows, rows[1:]):
            if a["segment"] != b["segment"]:
                assert a["accepted_symbols"] < b["first_accepted_symbol"]
        fits = [row for row in rows if row["classified"]]
        assert fits and all(row["fit"]["residual_dof"] == 0
                            and row["fit"]["residual_hz"][0] is not None
                            and not row["levels"][0]["included"] for row in fits)


def main():
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        if sys.argv[1] == "--gui":
            for protocol in ("dmr", "m17"):
                iq = root / f"{protocol}.cf32"
                iq_file(iq, protocol, 1., 0.)
                rate = 48000 if protocol == "m17" else 64000
                iq.with_suffix(".cf32.txt").write_text(
                    f"format=cf32\ninput_profile=channel\nprotocol={protocol}\n"
                    f"sample_rate={rate}\n",
                    encoding="utf-8",
                )
                subprocess.run([sys.argv[2], "--levels", str(iq)], check=True)
            return
        cli = sys.argv[1]
        protocols = ("dmr",) if "--dmr-only" in sys.argv else ("dmr", "m17")
        for protocol in protocols:
            replay(cli, root, protocol, 1., 0.)
            replay(cli, root, protocol, .8, 1000.)
            replay(cli, root, protocol, 1.2, -1000.)


if __name__ == "__main__":
    main()
