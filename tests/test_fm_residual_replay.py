"""Independent TX generation for the matched-reference IQ regressions."""

import csv
import json
import math
from pathlib import Path
import random
import struct
import subprocess
import sys
import tempfile


def pulse(t, beta):
    if abs(t) < 1e-12:
        return 1 - beta + 4 * beta / math.pi
    if abs(abs(4 * beta * t) - 1) < 1e-12:
        theta = math.pi / (4 * beta)
        return beta / math.sqrt(2) * ((1 + 2 / math.pi) * math.sin(theta) +
                                     (1 - 2 / math.pi) * math.cos(theta))
    theta = math.pi * t
    return (math.sin((1 - beta) * theta) +
            4 * beta * t * math.cos((1 + beta) * theta)) / (theta * (1 - (4 * beta * t)**2))


def fixture(directory, protocol, *, raw=True, clip=False, calibrated=False,
            gaps=True, symbol_count=250):
    directory.mkdir(parents=True, exist_ok=True)
    hz, beta, span = (648, .2, 5) if protocol == "dmr" else (800, .5, 4)
    rate = 256000 if raw else (64000 if protocol == "dmr" else 48000)
    shift = 96000 if raw else 0
    nominal_start = 100
    fractional = .43
    actual_start = nominal_start + fractional * rate / 48000
    ppm, gain, carrier = (31, 1.14, 325)
    sps = rate / (4800 * (1 + ppm * 1e-6))
    prng = random.Random(37 if protocol == "dmr" else 58)
    symbols = [prng.choice((-3, -1, 1, 3)) for _ in range(symbol_count)]
    scale = hz * math.sqrt(10 / sum(pulse(i / 10, beta)**2 for i in range(-10*span, 10*span+1)))
    end = int((len(symbols) + span) * sps + actual_start)
    iq, manifest = directory / "test.cf32", directory / "symbols.csv"
    # Simpson integration on each IQ interval. The analyzer separately uses an
    # antiderivative lookup and synthesizes its own oscillator and FM IQ.
    def deviation(t):
        k = (t - actual_start) / sps
        lo = max(0, math.ceil(k - span))
        hi = min(len(symbols) - 1, math.floor(k + span))
        v = gain * scale * sum(symbols[i] * pulse(k - i, beta) for i in range(lo, hi + 1))
        return min(1000, v) if clip else v

    with iq.open("wb") as stream:
        phase = 0.0
        left = deviation(-1)
        for i in range(end):
            right = deviation(i)
            mean = (left + 4 * deviation(i - .5) + right) / 6
            phase += 2 * math.pi * (carrier - shift + mean) / rate
            left = right
            drop = gaps and 170 < (i-actual_start)/sps < 186
            amp = 0 if drop else .52
            stream.write(struct.pack("<ff", amp * math.cos(phase), amp * math.sin(phase)))
    with manifest.open("w", encoding="utf-8") as stream:
        stream.write(
            f"# fm_reference=1\n# protocol={protocol}\n# format={'raw' if raw else 'channel'}-cf32\n"
            f"# input_rate={rate}\n# tuner_offset_hz={shift}\n"
            f"# path={'wide' if raw and not calibrated else 'narrow'}\n"
            f"# channel_bandwidth_hz={8000 if calibrated else 12000}\n"
            f"# first_symbol_iq_pair={nominal_start}\n# symbol_clock_ppm={ppm}\n"
            f"# model_gain={gain if calibrated else 1}\n"
            f"# model_carrier_hz={carrier if calibrated else 0}\n"
            "symbol_index,level\n"
        )
        for i, level in enumerate(symbols):
            if gaps and 66 <= i < 81:
                if i == 66:
                    stream.write(f"{i},?\n")
            else:
                stream.write(f"{i},{level}\n")
    return iq, manifest


def run(cli, root, case, protocol, **kwargs):
    iq, manifest = fixture(root / case, protocol, **kwargs)
    output = root / case / "residual"
    subprocess.run([cli, "--reference-residual", str(iq), str(manifest), str(output)], check=True)
    info = json.loads((output / "metadata.json").read_text())
    with (output / "residual.csv").open(newline="") as stream:
        rows = list(csv.DictReader(stream))
    assert len(rows) == info["sample_count"]
    assert sum(r["comparison_valid"] == "1" for r in rows) == info["valid_sample_count"]
    assert all(not r["rx_model_residual_hz"] for r in rows if r["comparison_valid"] == "0")
    assert any(r["measured_valid"] == "1" and r["comparison_valid"] == "0" for r in rows)
    assert any(r["measured_valid"] == "0" for r in rows)
    def row_near(symbol):
        seconds = 100 / info["input_rate"] + symbol / 4800
        return min(rows, key=lambda row: abs(float(row["source_seconds"]) - seconds))
    unknown = row_near(75)
    lost = row_near(178)
    assert unknown["measured_valid"] == "1" and unknown["comparison_valid"] == "0", unknown
    assert lost["measured_valid"] == "0" and lost["comparison_valid"] == "0", lost
    valid = [r for r in rows if r["comparison_valid"] == "1"]
    rms = math.sqrt(sum(float(r["rx_model_residual_hz"]) ** 2 for r in valid) / len(valid))
    assert abs(rms - info["rx_model_fit"]["rms_hz"]) < 1e-3
    return info


def check(cli, root):
    for protocol in ("dmr", "m17"):
        for raw in (False, True):
            result = run(cli, root, f"{protocol}-{raw}", protocol, raw=raw)
            fitted = result["rx_model_fit"]
            assert fitted["rms_over_nominal_inner"] < .01, result
            assert abs(fitted["delay_samples_48k"] - .43) < .03, fitted
            assert abs(fitted["gain"] - 1.14) < .01, fitted
            assert abs(fitted["offset_hz"] - 325) < 2, fitted
            print(f"{protocol} {result['iq_format']}: {fitted['rms_hz']:.3f} Hz", flush=True)

        matched = run(cli, root, f"{protocol}-matched", protocol, calibrated=True)
        assert matched["rx_model_fit"]["rms_over_nominal_inner"] < .01, matched
        assert matched["nominal_fit"]["rms_hz"] > 4 * matched["rx_model_fit"]["rms_hz"], matched
        print(f"{protocol} narrow: {matched['nominal_fit']['rms_hz']:.3f} Hz nominal,"
              f" {matched['rx_model_fit']['rms_hz']:.3f} Hz modeled", flush=True)

        clipped = run(cli, root, f"{protocol}-clip", protocol, clip=True)
        assert clipped["rx_model_fit"]["rms_hz"] > 150, clipped

    iq, manifest = fixture(root / "unknown", "dmr")
    manifest.write_text(manifest.read_text().split("symbol_index,level")[0] +
                        "# symbol_source=receiver_decisions\nsymbol_index,level\n0,?\n",
                        encoding="utf-8")
    out = root / "unknown-result"
    subprocess.run([cli, "--reference-residual", str(iq), str(manifest), str(out)], check=True)
    result = json.loads((out / "metadata.json").read_text())
    assert result["valid_sample_count"] == 0 and result["rx_model_fit"] is None
    assert result["reference_source"] == "receiver_decisions"


if __name__ == "__main__":
    if sys.argv[1] == "--fixtures":
        output = Path(sys.argv[2])
        for mode in ("dmr", "m17"):
            fixture(output / mode, mode)
            fixture(output / f"{mode}-clipped", mode, clip=True)
    else:
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            if sys.argv[1] == "--gui":
                iq, reference = fixture(output, "dmr", calibrated=True)
                subprocess.run([sys.argv[2], "--fm-reference", str(iq), str(reference)], check=True)
            else:
                check(sys.argv[1], output)
