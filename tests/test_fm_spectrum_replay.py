"""Exercise the baseband spectrum on synthetic raw IQ and the Qt replay path."""

import csv
import json
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def fixture(path, distorted=False, seconds=.55, gap=False):
    rate = 256000
    frequency = 1000
    with path.open("wb") as stream:
        for i in range(int(rate * seconds)):
            t = i / rate
            angle = 2 * math.pi * frequency * t
            phase = 2 * math.pi * (425 - 96000) * t + math.sin(angle)
            if distorted:
                phase += .025 * math.sin(2 * angle) + (.02 / 3) * math.sin(3 * angle)
            amplitude = 0 if gap and .24 <= t < .30 else .5
            stream.write(struct.pack("<ff", amplitude * math.cos(phase),
                                     amplitude * math.sin(phase)))
    path.with_suffix(".cf32.txt").write_text(
        "format=cf32\ninput_profile=raw\nprotocol=dmr\nsample_rate=256000\n"
        "tuner_offset_hz=96000\nchannel_bw_hz=12000\n", encoding="utf-8",
    )


def replay(binary, source, output, path="wide", blocks="4096"):
    subprocess.run(
        [binary, str(source), "--raw-rate", "256000", "--raw-format", "cf32",
         "--tuner-offset", "96000", "--fm-only", "--fm-analysis", str(output),
         "--fm-spectrum", "--fm-path", path, "--fm-peak-hz", "1100",
         "--channel-bw", "10000" if path == "narrow" else "12000",
         "--fm-modulation-hz", "10000", "--fm-fft-averages", "2",
         "--block-size", blocks],
        check=True, capture_output=True, text=True,
    )
    return [json.loads(line) for line in (output / "fm_spectrum.jsonl").read_text().splitlines()]


def check(binary, root):
    pure = root / "pure.cf32"
    distorted = root / "distorted.cf32"
    fixture(pure)
    fixture(distorted, distorted=True, seconds=.8, gap=True)
    measured = replay(binary, pure, root / "wide-pure")
    assert measured[-1]["highest_harmonic"] == 10, measured[-1]
    assert measured[-1]["thd_percent"] < .1, measured[-1]
    assert abs(measured[-1]["fundamental_rms_hz"] - 1000 / math.sqrt(2)) < 7.07
    print(f"Wide IQ pure-tone THD floor: {measured[-1]['thd_percent']:.6f}%")

    wide = root / "wide"
    measured = replay(binary, distorted, wide)
    assert {row["segment"] for row in measured} == {1, 2}
    assert next(row for row in measured if row["segment"] == 2)["averages"] == 1
    r = measured[-1]
    assert r["highest_harmonic"] == 10 and not r["bandwidth_limited"], r
    assert abs(r["thd_percent"] - math.sqrt(29)) < .1, r
    assert abs(r["harmonics"][1]["dbc"] + 26.0206) < .3
    assert abs(r["harmonics"][2]["dbc"] + 33.9794) < .3
    print(f"Wide IQ distorted-tone THD: {r['thd_percent']:.6f}%")
    with (wide / "fm_spectrum.csv").open(newline="") as stream:
        bins = list(csv.DictReader(stream))
    assert len(bins) == r["fft_size"] // 2 + 1
    assert float(bins[0]["bin_hz"]) == 0 and float(bins[-1]["bin_hz"]) == 24000
    assert int(bins[-1]["end_sample_48k"]) == r["end_sample_48k"]
    peak = max(bins[1:], key=lambda row: float(row["bin_rms_hz"]))
    assert float(peak["bin_rms_hz"]) > 600
    assert abs(float(peak["psd_hz2_per_hz"]) -
               float(peak["bin_rms_hz"]) ** 2 / r["enbw_hz"]) < 1e-5

    blocked = root / "blocked"
    replay(binary, distorted, blocked, blocks="1,733,3073,17")
    for name in ("fm_spectrum.jsonl", "fm_spectrum.csv"):
        assert (blocked / name).read_bytes() == (wide / name).read_bytes()

    narrow = replay(binary, distorted, root / "narrow", path="narrow")[-1]
    assert narrow["bandwidth_limited"] and narrow["highest_harmonic"] == 2
    assert narrow["harmonics"][2]["dbc"] is None
    assert narrow["harmonics"][2]["rms_hz"] is None
    print(f"Narrow IQ measurable through H{narrow['highest_harmonic']}")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        if sys.argv[1] == "--gui":
            path = root / "distorted.cf32"
            fixture(path, distorted=True, seconds=2.2)
            subprocess.run([sys.argv[2], "--fm-spectrum", str(path)], check=True)
        else:
            check(sys.argv[1], root)
