"""Measure analytic FM signals on the public replay paths without sync."""

import csv
import json
import math
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def iq(path, rate, offset=0, peak=0, mod=0, tuning=0, gap=False, seconds=1/3):
    with path.open("wb") as stream:
        for i in range(int(rate * seconds)):
            t = i / rate
            phase = 2 * math.pi * (offset - tuning) * t
            if mod:
                phase += peak / mod * math.sin(2 * math.pi * mod * t)
            amplitude = 0.0 if gap and .115 <= t < .16 else .5
            stream.write(struct.pack("<ff", amplitude * math.cos(phase),
                                     amplitude * math.sin(phase)))


def scope_iq(path):
    rate = 256000
    phase = 0.0
    with path.open("wb") as stream:
        for i in range(3 * rate):
            peak = 1000 if i < 1.3 * rate else 800
            hz = 425 + (peak if i % 2560 < 1280 else -peak)
            phase += 2 * math.pi * (hz - 96000) / rate
            amplitude = 0 if .9 * rate <= i < 1.3 * rate else .5
            stream.write(struct.pack("<ff", amplitude * math.cos(phase),
                                     amplitude * math.sin(phase)))
    path.with_suffix(".cf32.txt").write_text(
        "format=cf32\ninput_profile=raw\nprotocol=dmr\nsample_rate=256000\n"
        "tuner_offset_hz=96000\nchannel_bw_hz=12000\n", encoding="utf-8",
    )


def replay(binary, source, out, *options, only=True, blocks="4096"):
    command = [binary, str(source), "--fm-analysis", str(out), "--block-size", blocks]
    if only:
        command.append("--fm-only")
    else:
        command += ["--events", str(out.with_suffix(".events"))]
    result = subprocess.run([*command, *options], text=True, capture_output=True, check=True)
    metadata = json.loads((out / "metadata.json").read_text())
    windows = [json.loads(row) for row in (out / "measurements.jsonl").read_text().splitlines()]
    with (out / "valid_intervals.csv").open(newline="") as stream:
        intervals = [(int(row["first_sample_48k"]), int(row["end_sample_48k"]),
                      int(row["segment"])) for row in csv.DictReader(stream)]
    assert metadata["sample_rate"] == 48000 and metadata["dropped_samples"] == 0
    assert (out / "fm_hz.f32").stat().st_size == 4 * metadata["sample_count"]
    assert sum(end - start for start, end, _ in intervals) == metadata["valid_sample_count"]
    for row in windows:
        assert any(start <= row["first_sample_48k"] < row["end_sample_48k"] <= end
                   and row["segment"] == segment for start, end, segment in intervals)
    return metadata, windows, intervals, result.stdout


def verify(windows, offset, peak):
    assert len(windows) >= 2
    for row in windows:
        assert not row["bandwidth_limited"] and abs(row["mean_hz"] - offset) <= 1, row
        target = peak / math.sqrt(2)
        assert abs(row["rms_deviation_hz"] - target) <= max(.01, .01 * target), row


def checks(binary, root):
    for offset in (0, 1000, -1000, 2500, -2500):
        source = root / f"cw-{offset}.cf32"
        iq(source, 48000, offset)
        metadata, windows, intervals, _ = replay(
            binary, source, root / f"cw-{offset}", "--channel-rate", "48000",
            "--fm-peak-hz", "0", "--fm-modulation-hz", "0")
        verify(windows, offset, 0)
        assert intervals == [(64, 16000, 1)]
        assert metadata["nominal_iq_bandwidth_hz"] is None
        assert abs(metadata["sample_zero_source_seconds"] + .5/48000) < 1e-14

    for rate, tuning in ((256000, 96000), (225001, 80000)):
        for frequency, peak in ((100, 500), (1000, 2000)):
            source = root / f"mod-{rate}-{frequency}.cf32"
            iq(source, rate, offset=-1000, peak=peak, mod=frequency, tuning=tuning)
            for path in ("narrow", "wide"):
                out = root / f"{source.stem}-{path}"
                metadata, windows, _, _ = replay(binary, source, out,
                    "--raw-rate", str(rate), "--tuner-offset", str(tuning),
                    "--fm-path", path, "--fm-peak-hz", str(peak),
                    "--fm-modulation-hz", str(frequency))
                verify(windows, -1000, peak)
                assert metadata["nominal_iq_bandwidth_hz"] == (
                    42000 if path == "wide" else 12000
                )
                assert metadata["planning_rf_half_range_hz"] == (
                    19000 if path == "wide" else 4750
                )
                print(f"{rate} S/s {path}, {frequency} Hz: "
                      f"mean={windows[-1]['mean_hz']:.3f} Hz, "
                      f"RMS={windows[-1]['rms_deviation_hz']:.3f} Hz", flush=True)

    source = root / "channel.cf32"
    iq(source, 64000, 1000, 2000, 1000)
    _, windows, _, result = replay(binary, source, root / "channel", only=False)
    assert "syncs=0" in result
    verify(windows, 1000, 2000)
    replay(binary, source, root / "fragmented", "--rx-filter", "bypass",
           only=False, blocks="1,13,967,4193")
    for name in ("fm_hz.f32", "valid_intervals.csv", "measurements.jsonl", "metadata.json"):
        assert (root / "channel" / name).read_bytes() == (
            root / "fragmented" / name).read_bytes(), name

    _, limited, _, _ = replay(binary, source, root / "limited", "--fm-input-bw", "4000")
    assert limited and all(w["bandwidth_limited"] and w["mean_hz"] is None
                           and w["rms_deviation_hz"] is None for w in limited)
    _, gated, intervals, _ = replay(binary, source, root / "gated", "--fm-gate-dbfs", "-3")
    assert not gated and not intervals

    # An external wide file supplies the frequency stream independently of Channel IQ.
    _, windows, _, _ = replay(binary, root / "cw-0.cf32", root / "external-wide",
        "--channel-rate", "48000", "--wide-iq", str(root / "cw--1000.cf32"),
        "--fm-path", "wide", "--fm-peak-hz", "0", "--fm-modulation-hz", "0")
    verify(windows, -1000, 0)
    original = (root / "cw--1000.cf32").read_bytes()
    for tag, data in (("short", original[:-8]), ("long", original + bytes(8))):
        invalid = root / f"{tag}.cf32"
        invalid.write_bytes(data)
        output = root / tag
        result = subprocess.run([binary, str(root / "cw-0.cf32"), "--fm-only",
            "--channel-rate", "48000", "--fm-analysis", str(output),
            "--fm-path", "wide", "--wide-iq", str(invalid)], capture_output=True)
        assert result.returncode and not any(output.iterdir()), tag

    source = root / "gap.cf32"
    iq(source, 48000, -1000, gap=True)
    _, windows, intervals, _ = replay(binary, source, root / "gap", "--channel-rate", "48000",
        "--fm-peak-hz", "0", "--fm-modulation-hz", "0", blocks="1,411,3072")
    verify(windows, -1000, 0)
    assert intervals == [(64, 5520, 1), (7680 + 64, 16000, 2)]


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        if sys.argv[1] == "--gui-scope":
            path = root / "square.cf32"
            scope_iq(path)
            subprocess.run([sys.argv[2], "--fm-scope", str(path)], check=True)
        elif sys.argv[1] == "--gui":
            for rate, tuning, profile in ((64000, 0, "channel"), (256000, 96000, "raw")):
                path = root / f"{profile}.cf32"
                iq(path, rate, offset=1000, peak=2000, mod=1000,
                   tuning=tuning, seconds=1.5)
                path.with_suffix(".cf32.txt").write_text(
                    f"format=cf32\ninput_profile={profile}\nprotocol=dmr\n"
                    f"sample_rate={rate}\ntuner_offset_hz={tuning}\nchannel_bw_hz=12000\n",
                    encoding="utf-8",
                )
                subprocess.run([sys.argv[2], "--fm", str(path)], check=True)
        else:
            checks(os.path.abspath(sys.argv[1]), root)
