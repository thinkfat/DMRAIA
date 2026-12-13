"""Compare the Qt matrix and cohort switches with the M2 offline export."""

import json
from pathlib import Path
import subprocess
import sys
import tempfile

from test_level_replay import iq_file
from test_symbol_history_replay import dmr_slots


def run(cli, gui, root, protocol):
    path = root / f"{protocol}.cf32"
    rate = 64000 if protocol == "dmr" else 48000
    symbols = dmr_slots() if protocol == "dmr" else None
    iq_file(path, protocol, 1, 0, symbols)
    seek_seconds = path.stat().st_size / (8 * rate) + .25
    with path.open("ab") as stream:
        stream.write(bytes(rate * 4))
    path.with_suffix(".cf32.txt").write_text(
        f"format=cf32\ninput_profile=channel\nprotocol={protocol}\nsample_rate={rate}\n",
        encoding="utf-8",
    )
    export = root / f"{protocol}.json"
    subprocess.run(
        [cli, str(path), "--protocol", protocol, "--channel-rate", str(rate),
         "--events", str(path.with_suffix(".csv")), "--symbol-history", str(export)],
        capture_output=True, check=True,
    )
    overall, *slots = json.loads(export.read_text())["scopes"]
    counts = [sum(cell["count"] for row in scope["matrix"] for cell in row)
              for scope in [overall, *slots]]
    matches = [scope["unconditional"][3]["count"] for scope in slots]
    subprocess.run(
        [gui, "--cohort", str(path), *map(str, counts + (matches if slots else [0]*4)),
         f"{seek_seconds:.3f}"], check=True,
    )


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        for mode in ("dmr", "m17"):
            run(*sys.argv[1:3], Path(directory), mode)
