"""Verify the transfer analysis using independently generated FM IQ."""

import csv
import json
import math
from pathlib import Path
import runpy
import subprocess
import sys
import tempfile


fixture = runpy.run_path(str(Path(__file__).with_name("test_fm_residual_replay.py")))["fixture"]


def run(cli, source, reference, output, *options):
    subprocess.run([cli, "--identify-transfer", str(source), str(reference), str(output),
                    *options], check=True)
    metadata = json.loads((output / "transfer_metadata.json").read_text())
    with (output / "transfer_dynamic.csv").open(newline="") as stream:
        dynamic = list(csv.DictReader(stream))
    with (output / "transfer_static.csv").open(newline="") as stream:
        static = list(csv.DictReader(stream))
    return metadata, dynamic, static


def check(cli, root):
    iq, symbols = fixture(root / "intact", "dmr", symbol_count=2400)
    good = root / "intact-transfer"
    metadata, dynamic, static = run(cli, iq, symbols, good)
    assert metadata["reference"] == "rx_model" and metadata["reference_source"] == "known_tx_symbols"
    assert metadata["welch_segments"] > 30, metadata
    assert 0.38 < metadata["removed_delay_samples_48k"] < .48, metadata
    assert abs(metadata["linear"]["gain"] - 1.14) < .02, metadata
    assert abs(metadata["linear"]["offset_hz"] - 325) < 3, metadata
    assert sum(int(row["count"]) for row in static if row["direction"] == "all") == metadata["valid_sample_count"]
    active = [r for r in dynamic if r["quality"] == "valid" and 500 <= float(r["frequency_hz"]) <= 2100]
    assert len(active) >= 10, active
    for row in active:
        assert abs(float(row["magnitude_db"]) - 20 * math.log10(1.14)) < .5, row
        assert abs(float(row["phase_deg"])) < 5, row
        assert float(row["coherence"]) > .99, row
    excluded = [r for r in dynamic if r["quality"] != "valid"]
    assert excluded and all(not row["phase_deg"] and not row["group_delay_seconds"]
                            for row in excluded)
    print(f"Wide IQ: {metadata['welch_segments']} windows,"
          f" gain {metadata['linear']['gain']:.5f},"
          f" offset {metadata['linear']['offset_hz']:.3f} Hz", flush=True)

    repeat = root / "repeat-transfer"
    run(cli, iq, symbols, repeat)
    for name in ("transfer_metadata.json", "transfer_static.csv",
                 "transfer_dynamic.csv", "transfer_scatter.csv"):
        assert (good / name).read_bytes() == (repeat / name).read_bytes()

    decisions = symbols.with_name("receiver-decisions.csv")
    decisions.write_text("# symbol_source=receiver_decisions\n" + symbols.read_text(encoding="utf-8"),
                         encoding="utf-8")
    nominal, invalid, _ = run(cli, iq, decisions, root / "insufficient-transfer",
                              "--reference", "nominal", "--minimum-segments", "1024")
    assert nominal["reference"] == "nominal" and nominal["reference_source"] == "receiver_decisions"
    assert nominal["welch_segments"] < nominal["minimum_segments"]
    assert all(r["quality"] == "insufficient_segments" and not r["magnitude_db"]
               for r in invalid[1:])

    iq, symbols = fixture(root / "clipped", "dmr", clip=True, symbol_count=2400)
    clipped, _, bins = run(cli, iq, symbols, root / "clipped-transfer")
    assert clipped["linear"]["validation_rms_hz"] > 200, clipped
    assert abs(clipped["quadratic"]["quadratic_per_hz"]) > .00005, clipped
    high = [b for b in bins if b["direction"] == "all" and float(b["low_hz"]) > 1500
            and b["mean_measured_hz"]]
    assert high and 1200 < float(high[-1]["mean_measured_hz"]) < 1500, high
    print(f"Clipped Wide IQ: linear validation RMS {clipped['linear']['validation_rms_hz']:.3f} Hz,"
          f" high-bin mean {high[-1]['mean_measured_hz']} Hz", flush=True)


if __name__ == "__main__":
    if sys.argv[1] == "--fixtures":
        output = Path(sys.argv[2])
        fixture(output / "dmr-intact", "dmr", symbol_count=2400)
        fixture(output / "dmr-clipped", "dmr", clip=True, symbol_count=2400)
    else:
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            if sys.argv[1] == "--gui":
                iq, reference = fixture(output, "dmr", symbol_count=1500)
                subprocess.run([sys.argv[2], "--fm-transfer", str(iq), str(reference)], check=True)
            else:
                check(sys.argv[1], output)
