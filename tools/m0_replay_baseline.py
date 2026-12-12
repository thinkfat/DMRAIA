#!/usr/bin/env python3
"""Prepare fixed M0 inputs and measure the existing Linux replay binaries."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import time
import wave


ROOT = Path(__file__).resolve().parents[1]
REFERENCE = ROOT / "tests/reference"
PROTOCOLS = {"dmr": 64000, "m17": 48000}
DURATION = 60


def prepare(directory):
    directory.mkdir()
    dmr = directory / "dmr.cf32"
    original = (REFERENCE / "inputs/dmr_voice_64ksps.cfile").read_bytes()
    size = DURATION * PROTOCOLS["dmr"] * 8
    with dmr.open("xb") as stream:
        for offset in range(0, size, len(original)):
            stream.write(original[:size - offset])
    dmr.with_suffix(".cf32.txt").write_text(
        "protocol=dmr\nformat=cf32\ninput_profile=channel\nsample_rate=64000\n"
    )
    speech = directory / "speech.wav"
    with wave.open(str(REFERENCE / "results/golden/TS2_full.wav"), "rb") as wav:
        assert (wav.getnchannels(), wav.getsampwidth(), wav.getframerate()) == (
            1, 2, 8000
        )
        pcm = wav.readframes(wav.getnframes())
    with wave.open(str(speech), "wb") as wav:
        wav.setparams((1, 2, 8000, 0, "NONE", "not compressed"))
        size = DURATION * 8000 * 2
        for offset in range(0, size, len(pcm)):
            wav.writeframesraw(pcm[:size - offset])
    generator = [
        sys.executable, str(ROOT / "tools/m17_wav_to_iq.py"), str(speech)
    ]
    for name, impairment in (
        ("m17", []),
        ("m17-noisy", ["--offset-hz", "350", "--noise-dbfs", "-50",
                        "--seed", "17"]),
    ):
        subprocess.run(
            [*generator, str(directory / (name + ".cf32")),
             "--source", "N0CALL", "--destination", "@ALL", *impairment],
            check=True,
        )
    with (directory / "SHA256SUMS").open("x") as stream:
        for path in sorted(directory.iterdir()):
            if path.name != "SHA256SUMS":
                digest = hashlib.sha256(path.read_bytes()).hexdigest()
                print(f"{digest}  {path.name}", file=stream)


def wait_usage(process):
    _, status, usage = os.wait4(process.pid, 0)
    process.returncode = os.waitstatus_to_exitcode(status)
    return {
        "exit": process.returncode,
        "user_s": usage.ru_utime,
        "system_s": usage.ru_stime,
        "peak_rss_kib": usage.ru_maxrss,
    }


def measure_cli(binary, iq, protocol, rate, output, env):
    command = [
        str(binary), str(iq), "--protocol", protocol, "--channel-rate",
        str(rate), "--events", str(output / "events.csv"), "--spectrum",
        str(output / "spectrum"),
    ]
    with (output / "replay.log").open("x") as log:
        started = time.monotonic()
        process = subprocess.Popen(command, stdout=log, stderr=log, env=env)
        result = wait_usage(process)
        result["wall_s"] = time.monotonic() - started
    if result["exit"]:
        raise RuntimeError(f"CLI replay failed, see {output / 'replay.log'}")
    result["effective_complex_samples_per_s"] = (
        iq.stat().st_size / 8 / result["wall_s"]
    )
    result["thread_cpu_percent"] = (
        100 * (result["user_s"] + result["system_s"]) / result["wall_s"]
    )
    return result


def read_threads(pid):
    threads = {}
    for task in Path(f"/proc/{pid}/task").iterdir():
        try:
            data = (task / "stat").read_text()
        except (FileNotFoundError, ProcessLookupError):
            continue
        opening, closing = data.find("("), data.rfind(")")
        fields = data[closing + 2:].split()
        threads[task.name] = (data[opening + 1:closing],
                              int(fields[11]) + int(fields[12]))
    return threads


def measure_gui(binary, iq, source_s, output, env):
    env = {**env, "QT_QPA_PLATFORM": "offscreen",
           "XDG_CONFIG_HOME": str(output / "config")}
    tick_rate = os.sysconf("SC_CLK_TCK")
    start = None
    observations = {}
    with (output / "gui.log").open("x") as log:
        process = subprocess.Popen(
            [str(binary), str(iq)], stdout=log, stderr=log, env=env
        )
        deadline = time.monotonic() + source_s + 20
        try:
            while time.monotonic() < deadline and process.poll() is None:
                now = time.monotonic()
                current = read_threads(process.pid)
                receiving = any(name == "dmr-rf"
                                for name, _ in current.values())
                if receiving and start is None:
                    start = now
                if start is not None:
                    for tid, (name, ticks) in current.items():
                        _, first, _ = observations.get(tid, (name, ticks, ticks))
                        observations[tid] = (name, first, ticks)
                    if not receiving:
                        break
                time.sleep(.1)
            else:
                raise RuntimeError(
                    f"GUI replay interrupted, see {output / 'gui.log'}"
                )
            elapsed = now - start
            if abs(elapsed - source_s) > 2:
                raise RuntimeError(f"GUI replay ended after {elapsed:.2f} s")
        finally:
            if process.returncode is None:
                process.terminate()
                result = wait_usage(process)
    if result["exit"] != -signal.SIGTERM:
        raise RuntimeError(f"GUI terminated unexpectedly, see {output / 'gui.log'}")
    cpu = {}
    for name, first, last in observations.values():
        cpu[name] = cpu.get(name, 0) + (last - first) / tick_rate
    return {
        "wall_s": elapsed,
        "peak_rss_kib": result["peak_rss_kib"],
        "termination_signal": -result["exit"],
        "thread_cpu_percent": {
            name: 100 * seconds / elapsed for name, seconds in sorted(cpu.items())
        },
    }


def measure(build, fixtures, output, repeats):
    output.mkdir()
    env = {**os.environ, "DMR_AUDIO_DECODER_DIR": "", "LC_ALL": "C"}
    for trial in range(1, repeats + 1):
        for protocol, rate in PROTOCOLS.items():
            path = output / f"{trial}-{protocol}"
            path.mkdir()
            iq = fixtures / f"{protocol}.cf32"
            source_s = iq.stat().st_size / 8 / rate
            result = {
                "trial": trial,
                "protocol": protocol,
                "source_s": source_s,
                "cli": measure_cli(
                    build / "dmr_replay", iq, protocol, rate, path, env
                ),
                "gui": measure_gui(
                    build / "dmr_analyzer", iq, source_s, path, env
                ),
            }
            line = json.dumps(result, sort_keys=True)
            (path / "timing.json").write_text(line + "\n")
            print(line, flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    inputs = commands.add_parser("prepare")
    inputs.add_argument("fixtures", type=Path)
    runner = commands.add_parser("measure")
    runner.add_argument("build", type=Path)
    runner.add_argument("fixtures", type=Path)
    runner.add_argument("output", type=Path)
    runner.add_argument("--repeats", type=int, default=3)
    args = parser.parse_args()
    if args.command == "prepare":
        prepare(args.fixtures.resolve())
    else:
        if args.repeats < 1:
            parser.error("--repeats must be at least one")
        measure(args.build.resolve(), args.fixtures.resolve(),
                args.output.resolve(), args.repeats)


if __name__ == "__main__":
    main()
