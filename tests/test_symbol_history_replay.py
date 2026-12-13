"""Check M2 cohorts on independently pulse-shaped DMR and M17 IQ."""

import itertools
import json
from pathlib import Path
import random
import struct
import subprocess
import sys
import tempfile

from test_level_replay import dibits, iq_file
from test_m17_replay import STREAM


def dmr_slots():
    rng = random.Random(37)
    words = ("5d577f7757ff", "7dffd5f55d5f")
    symbols = []
    for _, word in zip(range(32), itertools.cycle(words)):
        symbols.extend(rng.choices((-3, -1, 1, 3), k=54))
        symbols.extend(dibits(word))
        symbols.extend(rng.choices((-3, -1, 1, 3), k=66))
    return symbols


def read_history(cli, root, iq, protocol, check_without_export=False):
    rate = 64000 if protocol == "dmr" else 48000
    histories = []
    events = []
    for n, blocks in enumerate(("4096", "1,13,967,75", "262144")):
        path = root / f"{iq.stem}-{n}"
        export = path.with_suffix(".json")
        event = path.with_suffix(".csv")
        args = [cli, str(iq), "--protocol", protocol, "--channel-rate", str(rate),
                "--block-size", blocks]
        subprocess.run(
            [*args, "--events", str(event), "--symbol-history", str(export)],
            capture_output=True, check=True,
        )
        events.append(event.read_bytes())
        histories.append(export.read_bytes())
    assert len(set(histories)) == 1, (protocol, "block size dependence")
    assert len(set(events)) == 1, (protocol, "event dependence on block size")
    if check_without_export:
        event = root / f"{iq.stem}-baseline.csv"
        subprocess.run(
            [*args, "--events", str(event)], capture_output=True, check=True,
        )
        assert event.read_bytes() == events[0], (protocol, "changed decoder events")
    history = json.loads(histories[0])
    assert (history["schema_version"], history["protocol"]) == (1, protocol)
    expected_slots = [None, 1, 2] if protocol == "dmr" else [None]
    assert [row["timeslot"] for row in history["scopes"]] == expected_slots
    assert (0 <= history["first_observation"]["sample_index_48k"] <
            history["last_observation"]["sample_index_48k"] <
            history["processed_samples_48k"])
    for key in ("first_observation", "last_observation"):
        point = history[key]
        assert 0 <= point["fractional_sample"] < 1 and point["segment"] > 0
    return history


def check_cells(scope, nominal):
    unconditional = scope["unconditional"]
    matrix = scope["matrix"]
    tensor = scope["tensor"]
    assert len(matrix) == len(tensor) == len(unconditional) == 4

    def check(cell, level):
        count = cell["count"]
        if not count:
            assert all(value is None for key, value in cell.items() if key != "count")
            return
        assert (cell["stddev_hz"] is None) == (count == 1)
        assert abs(cell["nominal_residual_hz"] - cell["mean_hz"]
                   + nominal[level]) < 1e-6
        assert abs(cell["unconditional_residual_hz"] - cell["mean_hz"]
                   + unconditional[level]["mean_hz"]) < 1e-6
    for a in range(4):
        assert len(matrix[a]) == len(tensor[a]) == 4
        check(unconditional[a], a)
        for b in range(4):
            assert len(tensor[a][b]) == 4
            check(matrix[a][b], b)
            assert sum(cell["count"] for cell in tensor[a][b]) <= matrix[a][b]["count"]
            for cell in tensor[a][b]:
                check(cell, b)
    samples = sum(cell["count"] for cell in unconditional)
    pairs = sum(cell["count"] for row in matrix for cell in row)
    triples = sum(cell["count"] for plane in tensor for row in plane for cell in row)
    assert pairs == samples - scope["chains"]
    assert max(0, pairs - scope["chains"]) <= triples <= pairs
    return samples, pairs, triples


def verify(cli, root, protocol):
    iq = root / f"{protocol}-ideal.cf32"
    symbols = dmr_slots() if protocol == "dmr" else None
    iq_file(iq, protocol, 1, 0, symbols)
    history = read_history(cli, root, iq, protocol, True)
    nominal = history["nominal_hz"]
    assert nominal == ([-1944, -648, 648, 1944] if protocol == "dmr"
                       else [-2400, -800, 800, 2400])
    overall, *slots = history["scopes"]
    counts = check_cells(overall, nominal)
    assert counts[0] == history["confidence_counts"]["hard_decision"]
    assert history["confidence_counts"]["known"] == history["confidence_counts"]["corrected"] == 0
    assert counts[2] > 1000
    if slots:
        slot_counts = [check_cells(slot, nominal) for slot in slots]
        assert all(count[2] > 500 for count in slot_counts), slot_counts
        assert all(sum(count[i] for count in slot_counts) <= counts[i] for i in range(3))
    else:
        slot_counts = []
        # M17 has 184 payload decisions per frame. The excluded sync never
        # contributes neighbours even when every payload decision is classified.
        frames = 1 + 3 * len(STREAM)
        assert counts == (184 * frames, 183 * frames, 182 * frames)
        assert overall["chains"] == frames
    matrix = [cell for row in overall["matrix"] for cell in row if cell["count"] >= 30]
    tensor = [cell for plane in overall["tensor"] for row in plane
              for cell in row if cell["count"] >= 30]
    print(f"{protocol} counts={counts} slots={slot_counts} chains={overall['chains']} "
          f"uncertain={history['confidence_counts']['uncertain']} "
          f"matrix_isi_max_hz={max(abs(c['unconditional_residual_hz']) for c in matrix):.4f} "
          f"tensor_isi_max_hz={max((abs(c['unconditional_residual_hz']) for c in tensor), default=0):.4f}")

    # Repeat the burst sequence across a gated gap. Check the segment clock
    # and counts in a second test with independently fragmented input.
    interrupted = root / f"{protocol}-gap.cf32"
    rate = 64000 if protocol == "dmr" else 48000
    signal = iq.read_bytes()
    interrupted.write_bytes(signal + bytes(rate * 8 // 4) + signal)
    broken = read_history(cli, root, interrupted, protocol)
    broken_scope = broken["scopes"][0]
    assert check_cells(broken_scope, nominal)[0] > counts[0]
    assert broken_scope["chains"] > overall["chains"]
    if protocol == "m17":
        assert check_cells(broken_scope, nominal) == tuple(2 * n for n in counts)
        assert broken_scope["chains"] == 2 * overall["chains"]
        inverted = root / "m17-inverted.cf32"
        with inverted.open("wb") as stream:
            for i, q in struct.iter_unpack("<ff", signal):
                stream.write(struct.pack("<ff", i, -q))
        reversed_scope = read_history(cli, root, inverted, protocol)["scopes"][0]
        assert check_cells(reversed_scope, nominal) == counts
        for a in range(4):
            for b in range(4):
                direct = overall["matrix"][a][b]
                reverse = reversed_scope["matrix"][3 - a][3 - b]
                assert direct["count"] == reverse["count"]
                if direct["count"]:
                    assert abs(direct["mean_hz"] + reverse["mean_hz"]) < .01


def main():
    cli = sys.argv[1]
    protocols = ("dmr",) if "--dmr-only" in sys.argv else ("dmr", "m17")
    with tempfile.TemporaryDirectory() as directory:
        for protocol in protocols:
            verify(cli, Path(directory), protocol)


if __name__ == "__main__":
    main()
