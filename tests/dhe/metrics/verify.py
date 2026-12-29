"""python -B verify.py [PAIRED_JSON ENTRY_JSON] replays BM-402 arithmetic only.

Defaults to the two archived runs. A malformed or incomplete group exits
nonzero. This cannot authenticate the build or prove what code executed.
"""

import argparse
import json
from pathlib import Path
import random
from statistics import median

from measure import MODES, compare, expected, stats
from prepare import HERE, SCENARIOS


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def check_batch(row, count, checksum):
    times = row["batch_ns"]
    require(len(times) == count and all(type(t) is int and t > 0 for t in times), "times")
    require(row["checksum"] == checksum, "checksum")
    require(row["median_ns"] == (median(times[5:]) if count > 1 else None), "median")


def verify(paired, entry):
    sums = {name: expected(change) for name, change in SCENARIOS.items()}
    rng = random.Random(37)
    rows = paired["processes"]
    require(paired["seed"] == 37 and len(rows) == 72, "paired schedule")
    require(len({r["id"] for r in rows}) == 72, "duplicate process")
    for iteration in range(8):
        order = [(name, mode) for name in SCENARIOS for mode in MODES]
        rng.shuffle(order)
        for i, (name, mode) in enumerate(order):
            row = rows[iteration * 9 + i]
            require((row["round"], row["scenario"], row["mode"]) == (iteration, name, mode),
                    "process order")
            require(row["config"] == ("release" if iteration else "count"), "build")
            check_batch(row, 16 if iteration else 1, sums[name])
            require(row["setup_ns"] >= row["analysis_within_setup_ns"] >= 0, "setup")
            require(row["load_ns"] > 0 and row["peak_working_set_bytes"] > 0, "load or peak")
            if iteration:
                require(row["observed_ir"] is None and row["observed_aot"] is None, "tracing")
            else:
                mixed = {"base": 0, "cold": 1000, "hot": 901000}
                ir = {"mixed": mixed[name], "aot": 0, "ir": 1_000_000}[mode]
                require(row["observed_ir"] == ir and row["observed_aot"] == 1_000_000 - ir,
                        "backend counts")
    require(compare(rows) == paired["paired_ns"], "paired ratios")
    require(paired["manifest"]["variants"]["base"] == entry["base"], "different base")
    control = entry["processes"]
    require(len(control) == 14 and entry["run_id"] != paired["run_id"], "control schedule")
    ratios = []
    for pair in range(7):
        times = {}
        for i, mode in enumerate(("slot", "direct") if pair % 2 else ("direct", "slot")):
            row = control[pair * 2 + i]
            require(row["round"] == pair + 1 and row["mode"] == mode, "entry order")
            check_batch(row, 16, sums["base"])
            times[mode] = row["median_ns"]
        ratios.append(times["slot"] / times["direct"])
    require(stats(ratios) == entry["slot_over_direct"], "entry ratios")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("paired", nargs="?", type=Path, default=HERE / "paired.json")
    parser.add_argument("entry", nargs="?", type=Path, default=HERE / "entry.json")
    args = parser.parse_args()
    verify(json.loads(args.paired.read_text(encoding="utf-8")),
           json.loads(args.entry.read_text(encoding="utf-8")))
    print("BM-402 replay OK: 9 diagnostics, 63 timed processes, 14 entry controls")
