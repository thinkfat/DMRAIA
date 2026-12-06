"""Replay a fixed capture and compare with the standalone analyzer baseline."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile
import wave

import numpy as np
from spectral_reference import test_wide_cli
from raw_reference import test_raw
from rtl_reference import test_rtl

binary = Path(sys.argv[1]).resolve()
reference = Path(sys.argv[2]).resolve()
gold = reference / "results/golden"
capture = reference / "inputs/dmr_voice_64ksps.cfile"
with_audio = len(sys.argv) > 3 and sys.argv[3] != "--without-audio"


def pcm(path):
    with wave.open(str(path)) as f:
        assert (f.getnchannels(), f.getframerate(), f.getsampwidth()) == (
            1,
            8000,
            2,
        )
        return np.frombuffer(f.readframes(f.getnframes()), "<i2")


def run(folder, slot, blocks, checkpoints=False):
    folder.mkdir()
    cmd = [
        binary,
        capture,
        "--slot",
        str(slot),
        "--events",
        folder / "events.csv",
        "--block-size",
        blocks,
        "--slot-states",
        folder / "states.csv",
    ]
    if with_audio:
        cmd.extend(["--wav", folder / "audio.wav"])
    if slot == 2:
        cmd.extend(
            [
                "--measurements",
                folder / "measurements",
                "--spectrum",
                folder / "spectrum",
            ]
        )
    if checkpoints:
        cmd.extend(["--checkpoints", folder])
    result = subprocess.run(cmd, check=True, capture_output=True, text=True)
    stats = {
        k: int(v) for k, v in (kv.split("=") for kv in result.stdout.split())
    }
    expected = dict(
        samples48=949379,
        syncs=266,
        symbols=52560,
        eyes=1095,
        slot_events=322,
        voice_bursts=84 if slot == 2 else 0,
        pcm=158229 if with_audio else 0,
    )
    assert stats == expected, stats
    for name in ("events.csv", "states.csv"):
        assert (folder / name).read_bytes() == (gold / name).read_bytes(), name
    return pcm(folder / "audio.wav") if with_audio else None


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    primary = root / "primary"
    test_wide_cli(binary, root / "wide", with_audio)
    test_raw(binary, root, capture, with_audio)
    test_rtl(
        binary,
        root,
        Path(sys.argv[3]).resolve() if with_audio else None,
        with_audio,
    )
    if with_audio:
        # Compare the multithreaded receiver to the serial CLI on identical RF samples.
        cu8 = root / "rtl/source.cu8"
        wav = root / "raw-session.wav"
        subprocess.run(
            [
                binary,
                cu8,
                "--raw-format",
                "cu8",
                "--raw-rate",
                "256000",
                "--slot",
                "2",
                "--wav",
                wav,
                "--events",
                root / "raw-session.csv",
            ],
            check=True,
        )
        subprocess.run(
            [Path(sys.argv[3]).resolve(), cu8, wav, "256000"],
            check=True,
            timeout=90,
        )
    audio = run(primary, 2, "997", True)
    fragmented = run(root / "fragmented", 2, "1,7,2,4093,43,44,45,3,128")
    if with_audio:
        assert np.array_equal(audio, fragmented)
    for name in ("modulation.csv", "histogram.u32", "eye.u32"):
        assert (primary / "measurements" / name).read_bytes() == (
            root / "fragmented" / "measurements" / name
        ).read_bytes()
    for name in ("spectrum.csv", "waterfall.ppm", "spectrum.txt"):
        assert (primary / "spectrum" / name).read_bytes() == (
            root / "fragmented" / "spectrum" / name
        ).read_bytes()
    silent = run(root / "ts1", 1, "1,2,3,11,127")
    if with_audio:
        assert not np.any(silent)
    with np.load(gold / "replay.npz") as expected:
        directory = primary / "measurements"
        measured = np.loadtxt(
            directory / "modulation.csv", delimiter=",", skiprows=1
        )
        modulation = expected["modulation"]
        np.testing.assert_array_equal(measured[:, :2], modulation[:, :2])
        np.testing.assert_allclose(
            measured[:, [2, 3, 5, 7]],
            modulation[:, [2, 3, 5, 7]],
            atol=0.005,
            rtol=0,
        )
        np.testing.assert_allclose(
            measured[:, 4], modulation[:, 4], atol=0.015, rtol=0
        )
        np.testing.assert_allclose(
            measured[:, 6], modulation[:, 6], atol=1e-6, rtol=0
        )
        np.testing.assert_array_equal(
            np.fromfile(directory / "histogram.u32", "<u4"),
            expected["histogram"],
        )
        raster = np.fromfile(directory / "eye.u32", "<u4")
        # A few interpolated points can round to an adjacent pixel.
        eye = expected["eye"]
        assert (
            raster.shape == eye.shape
            and np.abs(raster.astype("i8") - eye).sum() <= 60
        )
        for name, tol in [
            ("fm64_hz", 0.03),
            ("fm48_hz", 0.03),
            ("rrc48_hz", 0.03),
            ("aligned48_power", 3e-9),
            ("symbols_hz", 0.03),
        ]:
            actual = np.fromfile(primary / (name + ".f32"), "<f4")
            np.testing.assert_allclose(
                actual, expected[name], atol=tol, rtol=0, err_msg=name
            )
        spectrum = primary / "spectrum"
        curve = np.loadtxt(spectrum / "spectrum.csv", delimiter=",", skiprows=1)
        np.testing.assert_array_equal(curve[:, 0], expected["spectrum"][:, 0])
        np.testing.assert_allclose(
            curve[:, 1], expected["spectrum"][:, 1], atol=0.003, rtol=0
        )
        assert (spectrum / "spectrum.txt").read_bytes() == (
            gold / "spectrum.txt"
        ).read_bytes()
        header = b"P6\n512 235\n255\n"
        waterfall = (spectrum / "waterfall.ppm").read_bytes()
        assert waterfall.startswith(header)
        pixels = np.frombuffer(waterfall[len(header) :], "u1").reshape(
            235, 512, 3
        )
        delta = np.abs(pixels.astype("i2") - expected["waterfall"])
        assert np.any(delta, axis=2).sum() < 10 and delta.max() <= 20
    if with_audio:
        np.testing.assert_array_equal(audio, pcm(gold / "TS2_full.wav"))
        print(
            "TS2 84 bursts, TS1 silent, PCM identical to the replay baseline."
        )
    bad = root / "broken.cf32"
    bad.write_bytes(b"123")
    out, events = root / "bad.wav", root / "bad.csv"
    if not with_audio:
        result = subprocess.run(
            [binary, capture, "--wav", out, "--events", events],
            env={
                **os.environ,
                "DMR_AUDIO_DECODER_DIR": str(root / "no-plugins"),
            },
            capture_output=True,
            text=True,
        )
        assert (
            result.returncode
            and "requires a compatible audio decoder plugin" in result.stderr
        )
        assert not out.exists() and not events.exists()
    cmd = [binary, bad, "--events", events]
    if with_audio:
        cmd.extend(["--wav", out])
    assert subprocess.run(cmd, capture_output=True).returncode
    assert not out.exists() and not events.exists()
    collision = out if with_audio else events
    collision.write_bytes(b"keep")
    assert subprocess.run(cmd, capture_output=True).returncode
    assert collision.read_bytes() == b"keep"
