#!/usr/bin/env python3
"""Replay the same DB0FDA interval across the M4 receive-filter sweep."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import csv
import hashlib
import json
import math
import os
from pathlib import Path
import platform
from statistics import median
import subprocess
import sys
import time

import numpy as np


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
from test_level_replay import root_cosine
from test_symbol_history_replay import dmr_slots

FILTERS = ("rrc-0.2", "rc-0.5", "bypass")
WIDTHS = (10000, 12000, 14000, 16000)
RATE = 256000
OFFSET = 96000
LABELS = (-3, -1, 1, 3)
NOMINAL = [-1944, -648, 648, 1944]
BASELINE = ("rrc-0.2", 12000)
FRAGMENTS = "1,13,967,75,8191"


def sha(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        while chunk := stream.read(1024 * 1024):
            digest.update(chunk)
    return digest.hexdigest()


def prepare(source, path, seconds):
    with Path(str(source) + ".txt").open(encoding="utf-8") as sidecar:
        meta = dict(line.rstrip().split("=", 1) for line in sidecar if "=" in line)
    if (meta["format"], int(meta["sample_rate"]), int(meta["tuner_offset_hz"])) != (
            "cu8", RATE, OFFSET) or source.stat().st_size % 2:
        raise ValueError("Expected complete CU8 pairs at 256 kS/s and +96 kHz DDC")
    pairs = round(seconds * RATE)
    if pairs < RATE or 2 * pairs > source.stat().st_size:
        raise ValueError("Replay prefix must be at least one second and fit the recording")
    with source.open("rb") as origin, path.open("xb") as target:
        remaining = 2 * pairs
        while remaining:
            chunk = origin.read(min(remaining, 1024 * 1024))
            if not chunk:
                raise ValueError("IQ file ended while copying its prefix")
            target.write(chunk)
            remaining -= len(chunk)
    iq = np.memmap(path, dtype="u1", mode="r").reshape(-1, 2)
    return {
        "source_file": source.name,
        "source_sha256": sha(source),
        "sidecar": meta,
        "interval_pairs": [0, pairs],
        "duration_seconds": pairs / RATE,
        "prefix_sha256": sha(path),
        "adc_min_iq": iq.min(axis=0).tolist(),
        "adc_max_iq": iq.max(axis=0).tolist(),
        "adc_rail_values": int(np.count_nonzero(iq == 0) + np.count_nonzero(iq == 255)),
    }


def synth(path, carrier_offset=0):
    rate = RATE * 3
    sps = rate // 4800
    levels = dmr_slots() * 8
    half = 5 * sps
    taps = np.array([root_cosine(n / sps, .2) for n in range(-half, half + 1)])
    taps *= 648 * math.sqrt(sps / np.dot(taps, taps))
    fm = np.zeros(len(levels) * sps + 2 * half)
    for i, symbol in enumerate(levels):
        start = i * sps
        fm[start:start + taps.size] += symbol * taps
    phase = np.cumsum(fm)[::3] * (2 * math.pi / rate)
    phase += 2 * math.pi * (carrier_offset - OFFSET) / RATE * np.arange(phase.size)
    iq = .5 * np.exp(1j * phase)
    pairs = np.rint(iq.view(np.float64) * 128 + 127.5).astype("u1")
    with path.open("xb") as stream:
        stream.write(bytes([128]) * (RATE // 20 * 2))
        stream.write(pairs.tobytes())
    return {
        "generator": "Analytic TX RRC 0.2, 10-symbol span, 768 kS/s FM integration",
        "seed": 37,
        "bursts": 32 * 8,
        "symbols": len(levels),
        "source_sha256": sha(path),
        "duration_seconds": path.stat().st_size / (2 * RATE),
        "carrier_offset_hz": carrier_offset,
        "added_awgn": False,
        "format": "cu8",
    }


def affine(y, indexes):
    x = [NOMINAL[i] for i in indexes]
    values = [y[i] for i in indexes]
    xc = sum(x) / len(x)
    yc = sum(values) / len(values)
    gain = sum((a - xc) * (b - yc) for a, b in zip(x, values)) / sum(
        (a - xc) ** 2 for a in x
    )
    center = yc - xc * gain
    residuals = [b - (center + gain * a) for a, b in zip(NOMINAL, y)]
    return gain, center, residuals


def level_summary(path):
    with path.open(encoding="utf-8") as stream:
        meta = json.loads(next(stream))
        windows = [json.loads(line) for line in stream]
    good = [w for w in windows if w["classified"] and w["fit"]["gain"] is not None
            and not any(level["preliminary"] for level in w["levels"])]
    result = {
        "window_symbols": meta["window_symbols"],
        "hop_symbols": meta["hop_symbols"],
        "minimum_count_per_cluster": meta["minimum_count"],
        "windows": len(windows),
        "qualified_windows": len(good),
    }
    if not good:
        return result
    means = [[l["mean_hz"] for l in w["levels"]] for w in good]
    centered = [[hz - sum(values) / 4 for hz in values] for values in means]
    upper = [affine(values, (1, 2, 3)) for values in means]
    qs = [[value for value in column if value is not None]
          for column in zip(*(w["separation"] for w in good))]
    result.update(
        levels_hz=[median(column) for column in zip(*means)],
        centered_levels_hz=[median(column) for column in zip(*centered)],
        minimum_counts=[min(w["levels"][i]["count"] for w in good) for i in range(4)],
        spacing_hz=[median(column) for column in zip(*(w["spacing_hz"] for w in good))],
        separation_q=[median(column) if column else None for column in qs],
        pair_center_asymmetry_hz=median((y[1] + y[2] - y[0] - y[3]) / 2 for y in means),
        all_gain=median(w["fit"]["gain"] for w in good),
        all_offset_hz=median(w["fit"]["offset_hz"] for w in good),
        all_four_rms_hz=median(w["fit"]["nonlinearity_rms_hz"] for w in good),
        upper_gain=median(x[0] for x in upper),
        upper_offset_hz=median(x[1] for x in upper),
        lower_residual_hz=median(x[2][0] for x in upper),
        lower_residual_p10_p90_hz=np.percentile([x[2][0] for x in upper], [10, 90]).tolist(),
    )
    return result


def history_summary(path):
    with path.open(encoding="utf-8") as stream:
        history = json.load(stream)
    scopes = []
    for scope in history["scopes"]:
        pairs = [cell for row in scope["matrix"] for cell in row]
        triples = [cell for plane in scope["tensor"] for row in plane for cell in row]
        levels = scope["unconditional"]

        def maximum(cells):
            return max((abs(cell["unconditional_residual_hz"])
                        for cell in cells if cell["count"] >= 30), default=None)

        scopes.append({
            "timeslot": scope["timeslot"],
            "levels": levels,
            "chains": scope["chains"],
            "pairs": sum(cell["count"] for cell in pairs),
            "triples": sum(cell["count"] for cell in triples),
            "matrix_max_abs_residual_hz_min_30": maximum(pairs),
            "tensor_max_abs_residual_hz_min_30": maximum(triples),
            "minus_three_by_previous": [row[0] for row in scope["matrix"]],
            "plus_three_by_previous": [row[3] for row in scope["matrix"]],
        })
    return {key: history[key] for key in ("first_observation", "last_observation",
        "confidence_counts", "processed_samples_48k")} | {"scopes": scopes}


def replay(binary, source, out, mode, width, blocks="4096"):
    out.mkdir(parents=True)
    env = {**os.environ, "LC_ALL": "C", "DMR_AUDIO_DECODER_DIR": ""}
    command = [
        str(binary), str(source), "--protocol", "dmr", "--raw-format", "cu8",
        "--raw-rate", str(RATE), "--tuner-offset", str(OFFSET), "--channel-bw",
        str(width), "--rx-filter", mode, "--events", str(out / "events.csv"),
        "--measurements", str(out / "legacy"), "--checkpoints", str(out / "checkpoints"),
        "--level-stats", str(out / "levels.jsonl"), "--level-window", "512",
        "--symbol-history", str(out / "history.json"), "--spectrum", str(out / "spectrum"),
        "--block-size", blocks,
    ]
    with (out / "replay.log").open("x", encoding="utf-8") as log:
        log.write(json.dumps(command) + "\n")
        log.flush()
        subprocess.run(command, env=env, stdout=log, stderr=subprocess.STDOUT, check=True)


def summarize(out, source, mode, width):
    legacy = out / "legacy/modulation.csv"
    with legacy.open(newline="") as stream:
        rows = [r for r in csv.DictReader(stream) if r["valid"] == "1"]
    keys = ("offset_hz", "inner_hz", "outer_hz", "rms_hz", "rms_over_inner")
    raw = dict(line.split("=", 1) for line in
               (out / "spectrum/spectrum.txt").read_text().splitlines())

    def metric(key):
        value = float(raw[key])
        return value if math.isfinite(value) else None

    history_file = out / "history.json"
    history = history_summary(history_file)
    diagnostic = json.loads((out / "diagnostic.json").read_text())
    assert diagnostic["samples_48k"] == history["processed_samples_48k"]
    assert diagnostic["trusted_decisions"] == sum(history["confidence_counts"][key]
        for key in ("known", "corrected", "hard_decision"))
    assert diagnostic["measured_decisions"] == sum(history["confidence_counts"].values())
    for i, level in enumerate(history["scopes"][0]["levels"]):
        for field in ("run_positions", "run_lengths"):
            cells = diagnostic[field][i]
            assert sum(cell["count"] for cell in cells) == level["count"]
            if level["count"]:
                mean = sum(c["mean"] * c["count"] for c in cells if c["count"]) / level["count"]
                assert abs(mean - level["mean_hz"]) < 1e-6
    matrix = json.loads(history_file.read_text())["scopes"][0]["matrix"]
    for eye in diagnostic["eyes"]:
        assert eye["matches"] == matrix[LABELS.index(eye["previous"])][LABELS.index(eye["current"])]["count"]
    return {
        "dataset": source.stem,
        "filter": mode,
        "channel_bandwidth_hz": width,
        "legacy": {key: median(float(r[key]) for r in rows) if rows else None for key in keys},
        "legacy_valid_windows": len(rows),
        "window_fits": level_summary(out / "levels.jsonl"),
        "history": history,
        "diagnostic": diagnostic,
        "spectrum_final": {key: metric(key) for key in ("obw99_hz", "channel_power_dbfs",
                                                          "noise_floor_dbfs_hz")},
    }


def run_probe(probe, source, out):
    env = {**os.environ, "LC_ALL": "C"}
    if source.stem.startswith("ideal"):
        env["DMR_AUDIO_DECODER_DIR"] = ""
    with (out / "diagnostic.json").open("x", encoding="utf-8") as log:
        subprocess.run([probe, out / "checkpoints", out], env=env, stdout=log, check=True)


def run_case(binary, probe, source, out, mode, width):
    started = time.monotonic()
    replay(binary, source, out, mode, width)
    run_probe(probe, source, out)
    result = summarize(out, source, mode, width)
    print(f"{source.stem} {mode} {width} {result['diagnostic']['measured_decisions']} "
          f"decisions ({time.monotonic() - started:.1f} s)", flush=True)
    return result


def check_repeat(first, second):
    roots = ("events.csv", "history.json", "levels.jsonl", "legacy", "spectrum",
             "checkpoints", "diagnostic.json", *(p.name for p in sorted(first.glob("eye-*.ppm"))))
    checked = {}
    for entry in roots:
        path = first / entry
        for file in sorted(path.rglob("*")) if path.is_dir() else [path]:
            if file.is_file():
                relative = file.relative_to(first)
                digest = sha(file)
                if digest != sha(second / relative):
                    raise RuntimeError(f"Replay depends on block grouping: {relative}")
                checked[str(relative)] = digest
    return checked


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("probe", type=Path)
    parser.add_argument("capture", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--seconds", type=float, default=30)
    parser.add_argument("--jobs", type=int, default=2)
    args = parser.parse_args()
    binary, probe, capture, out = (p.resolve() for p in
                                    (args.binary, args.probe, args.capture, args.output))
    out.mkdir()
    real = out / "db0fda.cu8"
    ideal = out / "ideal.cu8"
    shifted = out / "ideal-offset.cu8"
    metadata = prepare(capture, real, args.seconds)
    synthetic = synth(ideal)
    synthetic_shifted = synth(shifted, -1000)
    with (out / "frequency-response.csv").open("x") as stream:
        subprocess.run([probe, "--filters"], stdout=stream, check=True)
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        cases = [
            pool.submit(run_case, binary, probe, source,
                        out / f"{source.stem}-{mode}-{width}", mode, width)
            for source in (real, ideal) for mode in FILTERS for width in WIDTHS
        ]
        cases.append(pool.submit(run_case, binary, probe, shifted,
                     out / f"{shifted.stem}-{BASELINE[0]}-{BASELINE[1]}", *BASELINE))
        runs = [case.result() for case in cases]
    mode, width = BASELINE
    repeated = out / "db0fda-repeat"
    replay(binary, real, repeated, mode, width, FRAGMENTS)
    run_probe(probe, real, repeated)
    checked = check_repeat(out / f"db0fda-{mode}-{width}", repeated)
    with (out / "frequency-response.csv").open(newline="") as stream:
        response = [{k: float(v) for k, v in row.items()} for row in csv.DictReader(stream)]
    result = {
        "schema_version": 1,
        "revision": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip(),
        "platform": platform.platform(),
        "capture": metadata,
        "ideal": synthetic,
        "ideal_offset_control": synthetic_shifted,
        "run_length_and_position_bins": ["1", "2", "3", "4-7", "8+"],
        "raw_output_per_case": "{dataset}-{filter}-{channel_bandwidth_hz}/",
        "level_order": LABELS,
        "frequency_response": response,
        "repeat": {"filter": mode, "bandwidth_hz": width, "blocks": FRAGMENTS,
                   "identical_exports_sha256": checked},
        "runs": runs,
    }
    with (out / "report.json").open("x", encoding="utf-8") as report:
        json.dump(result, report, indent=2, allow_nan=False)
        report.write("\n")


if __name__ == "__main__":
    main()
