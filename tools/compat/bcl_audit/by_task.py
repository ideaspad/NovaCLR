"""Join a reviewed TASK-054 execution ledger with the frozen declaration index by task."""
import argparse
from collections import Counter, defaultdict
import csv
import io
from pathlib import Path
import sys

from baseline import ROOT, baseline, require
from frozen import snapshot


COLUMNS = ("declared", "mapped", "unresolved", "NATIVE", "ORIGINAL", "overlap", "UNKNOWN",
           "indexed", "unindexed", "verified_literals", "other")
IDENTITY = ("assembly_identity", "type", "kind", "name", "signature")


def group(rows):
    tasks = defaultdict(Counter)
    seen = set()
    for row in rows:
        key = tuple(row[field] for field in IDENTITY)
        require(key not in seen, f"duplicate declaration: {key}")
        seen.add(key)
        route = row["observed"]
        require(route in ("NATIVE", "ORIGINAL", "NATIVE+ORIGINAL", "UNKNOWN"), f"invalid route: {route}")
        require(row["indexed"] in ("0", "1"), "invalid managed index flag")
        mapped = bool(row["tokens"])
        require(mapped == (row["static"] != "unresolved"), f"mapping mismatch: {key}")
        counts = tasks[row["task"]]
        counts["declared"] += 1
        counts["mapped" if mapped else "unresolved"] += 1
        counts["indexed" if row["indexed"] == "1" else "unindexed"] += 1
        counts.update(route.split("+"))
        counts["overlap"] += int(route == "NATIVE+ORIGINAL")
    return tasks


def summarize(ledger):
    require(ledger.name == "ledger.csv", "expected the execution ledger")
    expected = snapshot(ledger)["counts"]
    declared, indexed, partition, _ = baseline(ROOT / "tests/compat")
    with ledger.open(encoding="utf-8", newline="") as stream:
        tasks = group(csv.DictReader(stream))
    require(set(tasks) == set(declared), "task set mismatch")
    total = Counter()
    for task, counts in tasks.items():
        counts.update({key: partition["by_task"][task][key] for key in ("verified_literals", "other")})
        require(counts["declared"] == declared[task] and counts["indexed"] == indexed[task] and
                counts["unindexed"] == counts["verified_literals"] + counts["other"], f"index mismatch: {task}")
        require(counts["declared"] == counts["NATIVE"] + counts["ORIGINAL"] - counts["overlap"]
                + counts["UNKNOWN"], f"route mismatch: {task}")
        total.update(counts)
    for key in ("mapped", "unresolved", "NATIVE", "ORIGINAL", "overlap", "UNKNOWN"):
        require(total[key] == expected.get(key, 0), f"source total mismatch: {key}")
    return [*sorted(tasks.items()), ("TOTAL", total)]


def csv_bytes(result):
    # Keep the evidence bytes stable across platforms and shell encodings.
    output = io.StringIO(newline="")
    writer = csv.writer(output, lineterminator="\n")
    writer.writerow(["task", *COLUMNS])
    for name, values in result:
        writer.writerow([name, *(values[key] for key in COLUMNS)])
    return output.getvalue().encode("utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("ledger", type=Path)
    parser.add_argument("--output", type=Path, help="new UTF-8 CSV with LF endings (default: stdout)")
    options = parser.parse_args()
    data = csv_bytes(summarize(options.ledger))
    if options.output:
        with options.output.open("xb") as stream:
            stream.write(data)
    else:
        sys.stdout.buffer.write(data)
