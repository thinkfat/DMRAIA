"""Generate FM IQ with an analytic one-pole modulation gain curve."""

import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def fixture(path, segments):
    rate = 256000
    with path.open("wb") as stream:
        phase = 0.0
        for hz, voltage, seconds in segments:
            gain = 20000 / math.hypot(1, hz / 1000)
            peak = math.sqrt(2) * voltage * gain
            amplitude = .5 if hz else 0
            buffer = bytearray()
            for i in range(round(rate * seconds)):
                deviation = peak * math.sin(2 * math.pi * hz * i / rate)
                phase += 2 * math.pi * (425 - 96000 + deviation) / rate
                buffer.extend(struct.pack("<ff", amplitude * math.cos(phase),
                                          amplitude * math.sin(phase)))
                if len(buffer) >= 65536:
                    stream.write(buffer)
                    buffer.clear()
            stream.write(buffer)
    path.with_suffix(".cf32.txt").write_text(
        "format=cf32\ninput_profile=raw\nprotocol=dmr\nsample_rate=256000\n"
        "tuner_offset_hz=96000\nchannel_bw_hz=12000\n", encoding="utf-8",
    )


if __name__ == "__main__":
    if sys.argv[1] == "--fixtures":
        output = Path(sys.argv[2])
        output.mkdir(parents=True, exist_ok=True)
        for hz, volts in ((500, .1), (1000, .1), (1000, .05)):
            fixture(output / f"fm-{hz}hz-{volts:g}v.cf32", [(hz, volts, 6)])
    else:
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "one-pole.cf32"
            fixture(path, [(1000, .1, 2.2), (0, 0, .3), (500, .1, 5)])
            subprocess.run([sys.argv[1], "--fm-sweep", str(path)], check=True)
