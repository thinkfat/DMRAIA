"""Regression checks with a synthetic wideband IQ input."""

import numpy as np


def test_wide_cli(binary, folder, with_audio):
    import subprocess

    folder.mkdir()
    t = np.arange(32768) / 64000

    def tone(hz):
        return np.exp(2j * np.pi * t * hz)

    channel = 0.125 * tone(1500)
    source = channel + 0.0125 * tone(12656.25) + 0.00125 * tone(-12656.25)
    channel.astype("<c8").tofile(folder / "ch")
    source.astype("<c8").tofile(folder / "wide")
    cmd = [
        binary,
        folder / "ch",
        "--wide-iq",
        folder / "wide",
        "--spectrum",
        folder / "spec",
        "--events",
        folder / "events",
        "--block-size",
        "1,1023,17",
    ]
    if with_audio:
        cmd.extend(["--wav", folder / "a.wav"])
    subprocess.run(cmd, check=True, capture_output=True)
    info = dict(
        line.split("=")
        for line in (folder / "spec/spectrum.txt").read_text().splitlines()
    )
    assert info["profile"] == "wideband" and float(info["obw99_hz"]) > 0
    assert (
        abs(float(info["acp_upper_dbc"]) + 20) < 0.05
        and abs(float(info["acp_lower_dbc"]) + 40) < 0.05
    )
    assert abs(float(info["channel_power_dbfs"]) - 20 * np.log10(0.125)) < 0.05
    for name in [
        "spec/spectrum.txt",
        "spec/spectrum.csv",
        "spec/waterfall.ppm",
        "events",
    ] + (["a.wav"] if with_audio else []):
        (folder / name).unlink()
    with (folder / "wide").open("ab") as f:
        f.write(b"x")
    assert subprocess.run(cmd, capture_output=True).returncode
    assert not (folder / "a.wav").exists() and not list(
        (folder / "spec").iterdir()
    )
