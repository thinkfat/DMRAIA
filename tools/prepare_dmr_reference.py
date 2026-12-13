#!/usr/bin/env python3
"""Align DMR receiver decisions to Raw IQ and write M9/M10 symbol CSVs."""

import argparse
import json
from pathlib import Path
import sys
import warnings

import numpy as np


FM_RATE = 48000
SYMBOL_RATE = 4800
CHANNEL_RATE = 64000


def read_sidecar(iq):
    sidecar = iq.with_suffix(iq.suffix + ".txt")
    lines = (line.strip() for line in sidecar.read_text(encoding="utf-8").splitlines())
    meta = dict(line.split("=", 1) for line in lines if line and not line.startswith("#"))
    if meta.get("protocol", "dmr") != "dmr" or meta.get("input_profile", "raw") != "raw":
        raise ValueError("the sidecar must describe Raw DMR IQ")
    required = ("format", "sample_rate", "tuner_offset_hz", "channel_bw_hz")
    if any(key not in meta for key in required):
        raise ValueError(f"{sidecar} needs {', '.join(required)}")
    if meta["format"] not in ("cu8", "cf32"):
        raise ValueError(f"unsupported Raw IQ format {meta['format']!r}")
    return meta


def read_csv(path, columns):
    with warnings.catch_warnings():
        warnings.filterwarnings("ignore", message=r"loadtxt: input contained no data")
        rows = np.loadtxt(path, delimiter=",", skiprows=1, ndmin=2)
    if not rows.size:
        raise ValueError(f"no data in {path}")
    if rows.shape[1] != columns or not np.isfinite(rows).all():
        raise ValueError(f"invalid numeric data in {path}")
    if np.any(np.diff(rows[:, 0]) < 0):
        raise ValueError(f"sample positions are out of order in {path}")
    return rows


def estimate_clock(sync):
    # The analyzer's phase wraps at ten samples. Resolve that wrap on
    # zero-error accepted syncs, then fit a single clock to their anchors.
    quality = (sync[:, 3] >= .94) & (sync[:, 4] == 0)
    good = sync[quality]
    if len(good) < 2 or good[-1, 0] == good[0, 0]:
        raise ValueError(
            "at least two timed zero-error syncs with correlation ≥ 0.94 are needed"
        )
    phase = np.unwrap(good[:, 2] * 2 * np.pi / 10) * 10 / (2 * np.pi)
    frames = good[:, 0] / 10
    center = float(np.mean(frames))
    drift, centered_phase = np.polyfit(frames - center, phase, 1)
    phase_zero = centered_phase - drift * center
    period = 10 + drift
    ppm = (10 / period - 1) * 1e6
    if not np.isfinite(ppm) or abs(ppm) > 1000:
        raise ValueError("the estimated clock is outside the FM reference range (±1000 ppm)")
    error = phase - (phase_zero + drift * frames)
    return phase_zero, period, {
        "used_syncs": len(good),
        "symbol_clock_ppm": ppm,
        "sync_clock_rms_48k_samples": float(np.sqrt(np.mean(error**2))),
    }


def write_reference(destination, meta, start, stop, coarse_start, stop_ordinal,
                    first_symbol, ppm, path, levels):
    with destination.open("x", encoding="utf-8") as file:
        file.write(
            "# fm_reference=1\n# protocol=dmr\n# symbol_source=receiver_decisions\n"
            f"# format=raw-{meta['format']}\n# input_rate={meta['sample_rate']}\n"
            f"# tuner_offset_hz={meta['tuner_offset_hz']}\n"
            f"# channel_bandwidth_hz={meta['channel_bw_hz']}\n# path={path}\n# gate_dbfs=-75\n"
        )
        for field, key in (("rf_hz", "channel_hz"), ("rf_gain_db", "rf_gain_db"),
                           ("if_gain_db", "if_gain_db")):
            if key in meta and meta[key]:
                file.write(f"# {field}={meta[key]}\n")
        file.write(
            f"# first_iq_pair={start}\n# iq_pairs={stop-start}\n"
            f"# first_symbol_iq_pair={first_symbol:.9f}\n"
            f"# symbol_clock_ppm={ppm:.9f}\n# max_delay_samples=8\n"
            "symbol_index,level\n"
        )
        for i in range(coarse_start, stop_ordinal):
            if i in levels:
                file.write(f"{i-coarse_start},{levels[i]}\n")


def prepare(iq, directory, seconds, paths):
    meta = read_sidecar(iq)
    raw_rate = int(meta["sample_rate"])
    bytes_per_pair = 2 if meta["format"] == "cu8" else 8
    pairs, remainder = divmod(iq.stat().st_size, bytes_per_pair)
    if not pairs or remainder:
        raise ValueError("IQ file is empty or ends with an incomplete pair")
    clock = json.loads((directory / "checkpoint-clock.json").read_text(encoding="utf-8"))
    raw_delay = clock["ddc_delay_iq_pairs"]
    rrc_delay = clock["rx_rrc_delay_48k_samples"]
    if (clock["schema_version"] != 1 or clock["raw_rate"] != raw_rate or
            clock["tuner_offset_hz"] != int(meta["tuner_offset_hz"]) or
            clock["channel_bandwidth_hz"] != int(meta["channel_bw_hz"])):
        raise ValueError("extractor settings and IQ sidecar differ")
    # Allow for receive FIR startup and end truncation. Reject checkpoints
    # from a shorter replay instead of extrapolating their timing.
    if abs(clock["processed_samples_48k"] - pairs * FM_RATE / raw_rate) > 128:
        raise ValueError("the checkpoint duration does not match the IQ file")

    rows = read_csv(directory / "decisions.csv", 7)
    sync = read_csv(directory / "sync-timing.csv", 5)
    phase_zero, period, timing = estimate_clock(sync)
    # A decision near the end of a ten-sample processing frame can belong
    # to the next grid index. Associate it by sample position, not ordinal.
    ordinal = np.rint((rows[:, 0] - phase_zero) / period).astype(np.int64)
    indices, counts = np.unique(ordinal, return_counts=True)
    trusted = (rows[:, 5] != 0) & ~np.isin(ordinal, indices[counts > 1])
    if not np.any(trusted):
        raise ValueError("no unambiguous hard decisions remain")
    selected_levels = rows[trusted, 4]
    if not np.isin(selected_levels, (-3, -1, 1, 3)).all():
        raise ValueError("invalid DMR decision level")
    levels = dict(zip(ordinal[trusted], selected_levels.astype(int)))
    prefilter_origin = (64 / 3 - .5) / CHANNEL_RATE * raw_rate - raw_delay

    report = {
        "source": str(iq.resolve()),
        "iq_pairs": pairs,
        "duration_s": pairs / raw_rate,
        "metadata": meta,
        "observations": len(rows),
        "margin_accepted": int(np.count_nonzero(rows[:, 5])),
        "usable_after_removing_duplicate_ordinals": int(np.count_nonzero(trusted)),
        "accepted_syncs": len(sync),
        "sync_errors": int(sync[:, 4].sum()),
        "median_sync_correlation": float(np.median(sync[:, 3])),
        **timing,
        "ddc_delay_iq_pairs": raw_delay,
        "rx_rrc_delay_48k_samples": rrc_delay,
        "intervals": [],
    }

    segment = seconds * raw_rate
    report_path = directory / "extraction.json"
    planned = []
    for start in range(0, pairs, segment):
        stop = min(start + segment, pairs)
        start_second = start // raw_rate
        if stop % raw_rate == 0:
            label = f"{start_second:02d}-{stop // raw_rate:02d}s"
        else:
            label = f"{start_second:02d}-end"
        first = start * SYMBOL_RATE // raw_rate
        last = (stop * SYMBOL_RATE + raw_rate - 1) // raw_rate
        # Include neighboring symbols for reconstruction at the interval edges.
        coarse_start = max(0, first - 20)
        sample_48k = phase_zero + period * coarse_start - rrc_delay
        first_symbol = prefilter_origin + sample_48k * raw_rate / FM_RATE
        count = sum(i in levels for i in range(first, last))
        files = []
        if count:
            for path in paths:
                destination = directory / f"decisions-{path}-{label}.csv"
                planned.append((destination, start, stop, coarse_start,
                                last + 20, first_symbol, path))
                files.append(destination.name)
        report["intervals"].append({"seconds": [start / raw_rate, stop / raw_rate],
                                    "label": label, "trusted_in_interval": count,
                                    "reference_files": files})
    if not planned:
        raise ValueError("no usable decision falls within the IQ file")
    for path in [report_path, *(row[0] for row in planned)]:
        if path.exists():
            raise FileExistsError(f"output already exists: {path}")
    for destination, start, stop, first, last, first_symbol, path in planned:
        write_reference(destination, meta, start, stop, first, last, first_symbol,
                        timing["symbol_clock_ppm"], path, levels)
    with report_path.open("x", encoding="utf-8") as file:
        json.dump(report, file, indent=2)
        file.write("\n")
    print(f"{len(levels)} usable hard decisions, {len(planned)} reference CSVs in {directory}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("iq", type=Path,
                        help="Raw IQ file used to generate the checkpoints")
    parser.add_argument("directory", type=Path,
                        help="directory written by dmr_extract_decisions")
    parser.add_argument("--segment-seconds", type=int, choices=range(1, 11),
                        default=10, metavar="1..10",
                        help="duration of each reference interval (default: 10)")
    parser.add_argument("--path", choices=("both", "narrow", "wide"), default="both",
                        help="FM paths to emit (default: both)")
    args = parser.parse_args()
    paths = ("wide", "narrow") if args.path == "both" else (args.path,)
    try:
        prepare(args.iq, args.directory, args.segment_seconds, paths)
    except (OSError, KeyError, ValueError) as error:
        print(f"{parser.prog}: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
