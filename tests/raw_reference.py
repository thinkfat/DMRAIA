"""Exercise the RF-rate file input through the public CLI."""

import csv
import subprocess

import numpy as np


def taps(rate, cutoff, transition):
    length = int(53 * rate / (22 * transition)) | 1
    t = np.arange(length) - length // 2
    h = np.sinc(2 * cutoff / rate * t) * np.hamming(length)
    return h / h.sum()


def test_raw(binary, root, capture, with_audio):
    def wav(path):
        return ["--wav", path] if with_audio else []

    for rate, offset, fmt in [
        (256000, 96000, "cu8"),
        (1024000, 100000, "cf32"),
    ]:
        work = root / str(rate)
        work.mkdir()
        n = np.arange(rate // 4 + 3)

        def tone(f):
            return np.exp(2j * np.pi * f * n / rate)

        # Receiver DC stronger than desired signal; a nearby carrier is visible on the wide branch.
        x = 0.35 + 0.1 * tone(-offset + 1500) + 0.03 * tone(-offset + 12500)
        source = work / "input"
        if fmt == "cu8":
            u = np.rint(x.astype("<c8").view("<f4") * 128 + 127.5).astype("u1")
            u.tofile(source)
            x = ((u.astype("<f4") - 127.5) / 128).view("<c8")
        else:
            x = x.astype("<c8")
            x.tofile(source)
        for run, blocks in enumerate(["4096", "1,2,997,3,2048"]):
            out = work / str(run)
            out.mkdir()
            cmd = [
                binary,
                source,
                "--raw-rate",
                str(rate),
                "--raw-format",
                fmt,
                "--channel-bw",
                "10000",
                "--spectrum",
                out / "spec",
                "--checkpoints",
                out / "cp",
                *wav(out / "a.wav"),
                "--events",
                out / "e.csv",
                "--block-size",
                blocks,
            ]
            subprocess.run(cmd, check=True, capture_output=True)
            assert "profile=wideband" in (out / "spec/spectrum.txt").read_text()
            mixed = x * tone(offset)
            narrow = taps(rate, 5000, 2500)
            for name, h in [
                ("channel64", narrow),
                ("wide64", taps(rate, 21000, 4000)),
            ]:
                delay = (len(narrow) - len(h)) // 2
                expected = np.pad(np.convolve(mixed, h), (delay, 0))[
                    : len(x) : rate // 64000
                ]
                path = out / "cp" / (name + ".cf32")
                actual = np.fromfile(path, "<c8")
                np.testing.assert_allclose(actual, expected, rtol=0, atol=1e-6)
                if run:
                    assert (
                        path.read_bytes()
                        == (work / "0" / "cp" / path.name).read_bytes()
                    )
        # Removing one byte must fail and must not leave partial outputs.
        with source.open("r+b") as f:
            f.truncate(source.stat().st_size - 1)
        cmd = [
            binary,
            source,
            "--raw-rate",
            str(rate),
            "--raw-format",
            fmt,
            *wav(work / "bad.wav"),
            "--events",
            work / "bad.csv",
        ]
        assert (
            subprocess.run(cmd, capture_output=True).returncode
            and not (work / "bad.wav").exists()
        )

    # Lift the actual channel capture to RF rate (zero-order hold), then add DC and adjacent energy.
    # This is a constructed RF fixture, not a second off-air recording.
    work = root / "raw_dmr"
    work.mkdir()
    samples = np.memmap(capture, dtype="<c8", mode="r")
    source = work / "voice.cf32"
    with source.open("wb") as f:
        for start in range(0, len(samples), 65536):
            x = np.repeat(samples[start : start + 65536], 4)
            n = start * 4 + np.arange(len(x))
            shifted = x * np.exp(-2j * np.pi * 3 * n / 8)
            (
                shifted
                + 0.1
                + 0.01 * np.exp(2j * np.pi * (-96000 + 12500) * n / 256000)
            ).astype("<c8").tofile(f)
    cmd = [
        binary,
        source,
        "--raw-rate",
        "256000",
        "--slot",
        "2",
        *wav(work / "a.wav"),
        "--events",
        work / "e.csv",
        "--slot-states",
        work / "states.csv",
        "--spectrum",
        work / "spec",
    ]
    r = subprocess.run(cmd, check=True, capture_output=True, text=True)
    print("Constructed RF replay:", r.stdout.strip())
    assert "voice_bursts=84 " in r.stdout
    with (work / "states.csv").open() as f:
        last = list(csv.DictReader(f))[-1]
    assert (last["ts2_tg"], last["ts2_source"], last["ts1_source"]) == (
        "9",
        "2636678",
        "",
    )

    # Construct the same voice fixture on a raw clock with a fractional ratio.
    work = root / "fractional_dmr"
    work.mkdir()
    rate, offset = 225001, 80000
    count = (len(samples) * rate + 63999) // 64000
    source = work / "voice.cf32"
    with source.open("wb") as f:
        for start in range(0, count, 65536):
            n = np.arange(start, min(start + 65536, count), dtype=np.int64)
            x = samples[n * 64000 // rate]
            shifted = x * np.exp(-2j * np.pi * offset * n / rate)
            (shifted + 0.1).astype("<c8").tofile(f)
    r = subprocess.run(
        [
            binary,
            source,
            "--raw-rate",
            str(rate),
            "--slot",
            "2",
            "--events",
            work / "e.csv",
            "--slot-states",
            work / "states.csv",
            "--spectrum",
            work / "spec",
        ],
        check=True,
        capture_output=True,
        text=True,
    )
    assert "samples48=949379 " in r.stdout and "voice_bursts=84 " in r.stdout
    with (work / "states.csv").open() as f:
        last = list(csv.DictReader(f))[-1]
    assert (last["ts2_tg"], last["ts2_source"]) == ("9", "2636678")
