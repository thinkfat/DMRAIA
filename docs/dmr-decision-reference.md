# DMR receiver-decision reference tools

`dmr_extract_decisions` exports timestamped DMR hard decisions and accepted
sync anchors from replay checkpoints. `prepare_dmr_reference.py` maps
those decisions back to the original Raw IQ clock and writes symbol
references for the FM residual and transfer analyses.

These references are useful for exploratory replay and for checking the
analysis pipeline. The symbols come from the receiver under test and
can contain its decision errors. Measurements that require independent
transmitter truth need the actual TX symbol sequence.

## Build and input

The tools require a C++17 build, Python 3 and NumPy. The extractor runs
without Qt, an SDR device or an audio decoder plugin. Build the two
command-line executables in a dedicated directory, or add the
`dmr_extract_decisions` target to the build command for an already
configured CMake tree.

```sh
cmake -S . -B build/decision-tools -DDMR_BUILD_GUI=OFF -DDMR_BUILD_M17=OFF
cmake --build build/decision-tools --target dmr_replay dmr_extract_decisions
```

GNU Make also supports the two targets.

```sh
make build-make/dmr_replay build-make/dmr_extract_decisions
```

Use a Raw DMR IQ recording in CU8 or CF32 format with the adjacent capture
sidecar (for example `capture.cu8.txt`). The sidecar must contain
`format`, `sample_rate`, `tuner_offset_hz` and `channel_bw_hz`. Recording
frequency and gains are carried into the reference metadata when present.
The capture needs detectable DMR syncs for the clock fit.

## Extract and prepare

Run from the repository root. This example uses the settings of the
20.352 s capture recorded on 2026-12-13 at 438.3125 MHz. For another capture,
set the four replay parameters from its sidecar. Generate fresh checkpoints
from the complete recording with the RRC α = 0.2 receive filter. The tools
assume its 50-sample delay at 48 kS/s.

```sh
bin=build/decision-tools    # use build-make for the GNU Make executables
iq=build/dmr-iq-20261213-220137-103.cu8
out=$(mktemp -d build/dmr-decision-reference.XXXXXX)
format=cu8
rate=1024000
offset=100000
bandwidth=12500

DMR_AUDIO_DECODER_DIR="" "$bin/dmr_replay" "$iq" \
    --protocol dmr --raw-format "$format" --raw-rate "$rate" \
    --tuner-offset "$offset" --channel-bw "$bandwidth" \
    --rx-filter rrc-0.2 --events "$out/events.csv" \
    --checkpoints "$out/checkpoints"

"$bin/dmr_extract_decisions" "$out/checkpoints" "$out" \
    "$rate" "$offset" "$bandwidth"

python3 tools/prepare_dmr_reference.py "$iq" "$out" --segment-seconds 7
```

The extractor reads post-RRC frequency (`rrc48_hz.f32`) and aligned linear
power (`aligned48_power.f32`) at 48 kS/s. It writes the following files.

| File | Contents |
| --- | --- |
| `decisions.csv` | Fractional 48 kS/s sample position, receiver ordinal, timing segment, timeslot, 4FSK level (−3, −1, +1, +3), decision-margin flag and measured deviation in Hz. |
| `sync-timing.csv` | 48 kS/s sample index, timing phase, sync anchor, correlation and bit-error count for each accepted sync. |
| `checkpoint-clock.json` | Replay parameters, checkpoint length and DDC/RRC group delays in their respective sample units. |

The script checks the IQ duration and the sidecar parameters against the
extractor's metadata. It fits one symbol clock from accepted sync anchors
with zero bit errors and correlation of at least 0.94. It requires two or
more such anchors at distinct times. It drops decisions that fail the
receiver's margin test and all decisions that map to duplicated symbol
indices. The reference leaves those positions unknown and compensates for
the receive pipeline delays when mapping symbol positions to Raw IQ pairs.

`--segment-seconds` accepts 1–10 seconds and defaults to 10. The final
interval can be shorter. `--path` accepts `wide`, `narrow` or `both`
(default). The two paths use the same decisions. Each CSV sets the requested
FM analysis path and marks the symbols as `receiver_decisions`.
`extraction.json` records the clock-fit statistics, usable decision counts
and output files for each interval. Both tools refuse to overwrite their
existing outputs, so use a fresh output directory for another run.

## Analyze a reference

Use one of the prepared CSVs with the original Raw IQ file.

```sh
ref="$out/decisions-narrow-07-14s.csv"
"$bin/dmr_replay" --reference-residual "$iq" "$ref" "$out/residual"
"$bin/dmr_replay" --identify-transfer "$iq" "$ref" "$out/transfer"
```

The same IQ and CSV pair can be opened in **View → FM reference and
residual…** in the analyzer. See the [symbol reference format](modulation-analysis-m9.md)
and [transfer analysis](modulation-analysis-m10.md) for the corresponding
export fields.
