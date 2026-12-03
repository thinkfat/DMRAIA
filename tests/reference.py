"""Compare the standalone executable to the immutable Stage 1 capture and GNU Radio output."""
import csv
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import wave

import numpy as np
from spectral_reference import compare as compare_spectrum, test_wide_cli
from raw_reference import test_raw
from rtl_reference import test_rtl

binary = Path(sys.argv[1]).resolve()
reference = Path(sys.argv[2]).resolve()
gold = reference / "results/golden"
capture = reference / "inputs/dmr_voice_64ksps.cfile"
with_audio = len(sys.argv)>3 and sys.argv[3]!="--without-audio"


def pcm(path):
    with wave.open(str(path)) as f:
        assert (f.getnchannels(), f.getframerate(), f.getsampwidth()) == (1, 8000, 2)
        return np.frombuffer(f.readframes(f.getnframes()), "<i2")


def run(folder, slot, blocks, checkpoints=False):
    folder.mkdir()
    cmd = [binary, capture, "--slot", str(slot),
           "--events", folder/"events.csv", "--block-size", blocks, "--slot-states", folder/"states.csv"]
    if with_audio:
        cmd.extend(["--wav", folder/"audio.wav"])
    if slot==2:
        cmd.extend(["--measurements", folder/"measurements", "--spectrum", folder/"spectrum"])
    if checkpoints:
        cmd.extend(["--checkpoints", folder])
    result = subprocess.run(cmd, check=True, capture_output=True, text=True)
    stats = {k: int(v) for k, v in (kv.split("=") for kv in result.stdout.split())}
    expected = dict(samples48=949379, syncs=266, symbols=52560, eyes=1095, slot_events=322,
                    voice_bursts=84 if slot==2 else 0, pcm=158229 if with_audio else 0)
    assert stats == expected, stats
    with (folder/"events.csv").open() as f:
        events = csv.reader(f)
        assert next(events) == ["sample_48k", "slot", "pattern"]
        assert [list(map(int, row)) for row in events] == json.loads((gold/"slot_events.json").read_text())
    expected_changes = json.loads((gold/"slot_changes.json").read_text())
    expected_changes.append([949379, [["No signal", None, None], ["No signal", 9, 2636678]]])
    with (folder/"states.csv").open() as f:
        changes = []
        for row in csv.DictReader(f):
            slots = []
            for ts in ("ts1_", "ts2_"):
                tg = row[ts+"tg"]
                assert row[ts+"destination_type"] == ("group" if tg else "")
                assert row[ts+"destination"] == tg
                slots.append([row[ts+"state"], *[int(row[ts+k]) if row[ts+k] else None
                                                  for k in ("tg", "source")]])
            changes.append([int(row["sample_48k"]), slots])
        assert changes == expected_changes, changes
    return pcm(folder/"audio.wav") if with_audio else None


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    primary = root / "primary"
    test_wide_cli(binary, root/"wide", with_audio)
    test_raw(binary, root, capture, with_audio)
    test_rtl(binary, root, Path(sys.argv[3]).resolve() if with_audio else None, with_audio)
    if with_audio:
        # Compare the multithreaded receiver to the serial CLI on identical RF samples.
        cu8=root/"rtl/source.cu8"
        wav=root/"raw-session.wav"
        subprocess.run([binary,cu8,"--raw-format","cu8","--raw-rate","256000",
                        "--slot","2","--wav",wav,"--events",root/"raw-session.csv"],check=True)
        subprocess.run([Path(sys.argv[3]).resolve(),cu8,wav,"256000"],check=True,timeout=90)
    audio = run(primary, 2, "997", True)
    fragmented = run(root/"fragmented", 2, "1,7,2,4093,43,44,45,3,128")
    if with_audio:
        assert np.array_equal(audio, fragmented)
    for name in ("modulation.csv", "histogram.u32", "eye.u32"):
        assert (primary/"measurements"/name).read_bytes()==(root/"fragmented"/"measurements"/name).read_bytes()
    compare_spectrum(primary/"spectrum", reference, capture)
    for name in ("spectrum.csv","waterfall.ppm","spectrum.txt"):
        assert (primary/"spectrum"/name).read_bytes()==(root/"fragmented"/"spectrum"/name).read_bytes()
    silent = run(root/"ts1", 1, "1,2,3,11,127")
    if with_audio:
        assert not np.any(silent)
    with np.load(gold/"frontend.npz") as frontend, np.load(gold/"timing.npz") as timing:
        directory = primary/"measurements"
        measured = np.loadtxt(directory/"modulation.csv", delimiter=",", skiprows=1)
        symbols = timing["symbols_hz"]
        quality = timing["quality"][:, 255::64].T
        np.testing.assert_array_equal(measured[:,0], np.arange(256,len(symbols)+1,64))
        np.testing.assert_allclose(measured[:,[2,3,5]],quality[:,:3],atol=.005,rtol=0)
        np.testing.assert_allclose(measured[:,6],quality[:,3],atol=1e-6,rtol=0)
        np.testing.assert_allclose(measured[:,4],3*quality[:,1],atol=.015,rtol=0)
        # On this capture each accepted fit differs from its predecessor.
        changed = np.any(np.diff(quality,axis=0,prepend=np.zeros((1,4)))!=0,axis=1)
        np.testing.assert_array_equal(measured[:,1],changed)
        center = 0.
        prior, at = None, 0
        for symbol, offset in zip(measured[:,0], quality[:,0]):
            if prior is None and offset==0: continue
            if prior is not None and abs(float(offset)-prior)<=1e-5: continue
            error=float(offset)-center
            tau=.4 if abs(error)>350 else 2.
            center+=error if prior is None else -np.expm1(-(symbol-at)/(4800*tau))*error
            prior,at=float(offset),symbol
        assert abs(measured[-1,-1]-center)<.005
        expected_bins=np.histogram(symbols[-512:]-center,bins=160,range=(-3500,3500))[0]
        np.testing.assert_array_equal(np.fromfile(directory/"histogram.u32","<u4"),expected_bins)
        traces=timing["eyes_hz"].reshape(-1,20)[-200:]
        x=np.arange(457)
        y=np.array([np.interp(x,np.arange(20)*24,trace) for trace in traces])-center
        rows=np.rint((3500-y)/7000*299).astype(int)
        valid=(rows>=0)&(rows<300)
        expected_eye=np.bincount((rows*480+x)[valid],minlength=300*480)
        raster=np.fromfile(directory/"eye.u32","<u4")
        # A few interpolation results round to an adjacent pixel on native FM.
        assert raster.shape==expected_eye.shape and np.abs(raster-expected_eye).sum()<=60
        for name, tol in [("fm64_hz", .03), ("fm48_hz", .03), ("rrc48_hz", .03),
                          ("aligned48_power", 3e-9), ("symbols_hz", .03)]:
            actual = np.fromfile(primary/(name+".f32"), "<f4")
            expected = (timing if name=="symbols_hz" else frontend)[name]
            if name=="aligned48_power":
                expected = expected[:-50]  # padding from the reference delay's EOF drain
            np.testing.assert_allclose(actual, expected, atol=tol, rtol=0)
    if with_audio:
        ref = pcm(reference/"inputs/DG2FEF_TG9.wav")
        full = pcm(gold/"TS2_full.wav")
        offset = json.loads((gold/"summary.json").read_text())["reference_alignment_8k"]
        corr = np.corrcoef(ref, audio[offset:offset+len(ref)])[0, 1]
        assert len(ref)==84*480 and corr>=.90
        assert len(full)==len(audio) and np.corrcoef(full,audio)[0, 1]>=.99
        print(f"TS2 84 bursts, TS1 silent, PCM correlation {corr:.6f} at offset {offset}.")
    bad = root/"broken.cf32"
    bad.write_bytes(b"123")
    out, events = root/"bad.wav", root/"bad.csv"
    if not with_audio:
        result = subprocess.run([binary,capture,"--wav",out,"--events",events],
                                env={**os.environ,"DMR_AUDIO_DECODER_DIR":str(root/"no-plugins")},
                                capture_output=True,text=True)
        assert result.returncode and "requires a compatible audio decoder plugin" in result.stderr
        assert not out.exists() and not events.exists()
    cmd = [binary,bad,"--events",events]
    if with_audio:
        cmd.extend(["--wav",out])
    assert subprocess.run(cmd, capture_output=True).returncode
    assert not out.exists() and not events.exists()
    collision = out if with_audio else events
    collision.write_bytes(b"keep")
    assert subprocess.run(cmd,capture_output=True).returncode
    assert collision.read_bytes()==b"keep"
