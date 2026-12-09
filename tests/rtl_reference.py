"""Drive the real CLI through a deterministic USB callback fixture, then replay its recording."""

import os
from pathlib import Path
import signal
import subprocess
import sys
import time

import numpy as np


def test_rtl(binary, root, session, with_audio):
    def wav(path):
        return ["--wav", path] if with_audio else []

    folder = root / "rtl"
    folder.mkdir()
    macos = sys.platform == "darwin"
    lib = folder / ("librtlsdr.0.dylib" if macos else "librtlsdr.so.0")
    subprocess.run(
        [
            os.environ.get("CXX", "c++"),
            "-std=c++17",
            "-dynamiclib" if macos else "-shared",
            "-fPIC",
            "-pthread",
            Path(__file__).with_name("rtl_fixture.cpp"),
            "-o",
            lib,
        ],
        check=True,
    )
    samples = np.memmap(root / "raw_dmr" / "voice.cf32", dtype="<c8", mode="r")
    iq = folder / "source.cu8"
    with iq.open("wb") as f:
        for i in range(0, len(samples), 65536):
            # Remove the constructed DC pedestal, amplify the signal into the 8-bit range.
            x = (samples[i : i + 65536] - 0.1) * 8
            np.clip(np.rint(x.view("<f4") * 128 + 127.5), 0, 255).astype(
                "u1"
            ).tofile(f)
    env = {
        **os.environ,
        ("DYLD_LIBRARY_PATH" if macos else "LD_LIBRARY_PATH"): str(folder),
        "RTL_FIXTURE_IQ": str(iq),
    }
    if session:
        subprocess.run(
            [session, "--live-controls"], env=env, check=True, timeout=15
        )

    def live(out, extra, mode=None, check=True):
        out.mkdir()
        return subprocess.run(
            [
                binary,
                "--rtl",
                "0",
                "--channel-hz",
                "438312500",
                *wav(out / "a.wav"),
                "--events",
                out / "e.csv",
                "--slot-states",
                out / "s.csv",
                "--record-iq",
                out / "rx.cu8",
                *extra,
            ],
            env={**env, "RTL_FIXTURE_MODE": mode or ""},
            check=check,
            capture_output=True,
            text=True,
            timeout=45,
        )

    assert "fixture" in subprocess.check_output(
        [binary, "--list-devices"], env=env, text=True
    )
    out = folder / "primary"
    result = live(out, ["--seconds", "19"])
    assert (
        "voice_bursts=84 " in result.stdout
        and "dropped_pairs=0" in result.stderr
    ), result
    assert (out / "rx.cu8").read_bytes() == iq.read_bytes()[: 19 * 256000 * 2]
    metadata = (out / "rx.cu8.txt").read_text()
    assert (
        "replay_options=--raw-format cu8 --raw-rate 256000 --tuner-offset 96000 --channel-bw 12000"
        in metadata
    )
    assert "\nrf_gain_db=19.2\nif_gain_db=21\n" in metadata
    replay = folder / "file"
    replay.mkdir()
    r = subprocess.run(
        [
            binary,
            out / "rx.cu8",
            "--raw-rate",
            "256000",
            "--raw-format",
            "cu8",
            *wav(replay / "a.wav"),
            "--events",
            replay / "e.csv",
            "--slot-states",
            replay / "s.csv",
        ],
        check=True,
        capture_output=True,
        text=True,
    )
    assert result.stdout == r.stdout
    for name in (
        ("a.wav", "e.csv", "s.csv") if with_audio else ("e.csv", "s.csv")
    ):
        assert (out / name).read_bytes() == (replay / name).read_bytes()
    live(
        folder / "high",
        ["--seconds", "1", "--raw-rate", "1024000", "--ppm", "-17"],
    )
    for rate in (3199999, 3200000):
        testdir = folder / str(rate)
        result = live(
            testdir,
            [
                "--seconds",
                "1",
                "--raw-rate",
                str(rate),
                "--spectrum",
                testdir / "spectrum",
            ],
            "paced",
        )
        assert "dropped_pairs=0" in result.stderr, result
        assert (testdir / "rx.cu8").stat().st_size == 2 * rate
        assert f"sample_rate={rate}\n" in (testdir / "rx.cu8.txt").read_text()
    bad = live(folder / "overrun", [], "overflow", False)
    assert (
        bad.returncode
        and "overrun" in bad.stderr
        and "dropped_pairs=1048576" in bad.stderr
    )
    tiny = folder / "tiny"
    tiny.write_bytes(iq.read_bytes()[:16384])
    env["RTL_FIXTURE_IQ"] = str(tiny)
    bad = live(folder / "unplug", [], "disconnect", False)
    assert bad.returncode and "USB status -4" in bad.stderr
    assert (folder / "unplug" / "rx.cu8").read_bytes() == tiny.read_bytes()
    proc = subprocess.Popen(
        [
            binary,
            "--rtl",
            "0",
            "--channel-hz",
            "438312500",
            *wav(folder / "stop.wav"),
            "--events",
            folder / "stop.csv",
        ],
        env=env,
        stderr=subprocess.PIPE,
        text=True,
    )
    try:
        assert "channel_hz=" in proc.stderr.readline()
        time.sleep(0.1)
        proc.send_signal(signal.SIGINT)
        assert proc.wait(timeout=5) == 0
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait()
    print("Live fixture: 84 TS2 bursts and outputs match file replay.")
