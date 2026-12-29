"""Compare independently captured external call sites, allowing token renumbering."""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import re
import tempfile

from assign import digest, PACK_VERSION, require, SDK, write_csv
import priority

FIELDS = ("entry", "caller", "site", "opcode", "binding")
INPUTS = {"dll_sha256": "Priority.dll", "cases_sha256": "cases.tsv", "trace_sha256": "trace.tsv"}


def load_batch(folder, work, reader):
    # Prior captures may predate the current fixture. Recheck each against its
    # own assembly and trace instead of accepting a stale source hash as current.
    summary = json.loads((folder / "priority-summary.json").read_bytes())
    require((summary["sdk"], summary["runtime"]) == (SDK, PACK_VERSION), "different reference")
    require(all(re.fullmatch("[a-f0-9]{64}", summary[key]) and int(summary[key], 16)
                for key in ("native_sha256", "plain_sha256")) and
            summary["native_sha256"] != summary["plain_sha256"], "invalid host pair")
    raw = folder / "raw"
    for key, name in INPUTS.items():
        require(digest(raw / name) == summary[key], f"changed {name}")
    entries = summary["entries"]
    require(entries and entries == sorted(set(entries)) and
            summary["rows"] == len(entries) * priority.SAMPLES, "invalid entries")
    log = (folder / "run.txt").read_text(encoding="utf-8")
    require(priority.check_pass(log) == entries, "inconsistent host results")
    inputs = {}
    for line in (raw / "cases.tsv").read_text(encoding="utf-8").splitlines():
        owner, method, *values = line.split("\t")
        name = owner + "::" + method
        require(name not in inputs and len(values) == priority.SAMPLES and
                all(-(2**31) <= int(v) < 2**31 for v in values), "invalid reference case")
        inputs[name] = tuple(values)
    require(sorted(inputs) == entries, "inconsistent reference entries")

    calls = priority.inspect(raw / "Priority.dll", work, reader)
    _, observed = priority.join(calls, priority.read_trace(raw / "trace.tsv"), entries)
    path = folder / "priority-sites.csv"
    require(digest(path) == summary["sites_sha256"], "changed priority sites")
    with path.open(encoding="utf-8", newline="") as stream:
        rows = csv.reader(stream)
        require(next(rows, []) == [*priority.TRACE, "binding"] and list(rows) == observed,
                "archive differs from decoded external sites")

    # Overloads may share the same printable caller. Preserve multiplicity.
    sites = Counter()
    for row in observed:
        record = dict(zip((*priority.TRACE, "binding"), row, strict=True))
        sites[tuple(record[k] for k in FIELDS)] += 1
    return inputs, sites


def changes(previous, current):
    old, left = previous
    new, right = current
    require(old.keys() <= new.keys(), "removed entry")
    require(all(values == new[name] for name, values in old.items()), "changed reference")
    require(not left - right, "missing prior external site")
    return sorted(new.keys() - old.keys()), right - left


def compare(before, after, output):
    require(not output.exists(), "output exists")
    with tempfile.TemporaryDirectory(prefix="nclr-sites-") as tmp:
        work = Path(tmp) / "reader"
        reader = priority.build_reader(work)
        old = load_batch(before, work, reader)
        new = load_batch(after, work, reader)
    entries, sites = changes(old, new)
    report = {"before_sha256": digest(before / "priority-summary.json"),
              "after_sha256": digest(after / "priority-summary.json"),
              "before_sites": old[1].total(), "after_sites": new[1].total(),
              "new_entries": entries, "added_sites": sites.total(),
              "scope": "entry and external site comparison only"}
    output.mkdir(parents=True)
    write_csv(output / "sites.csv", [*FIELDS, "count"], [(*k, sites[k]) for k in sorted(sites)])
    (output / "summary.json").write_bytes((json.dumps(report, indent=2) + "\n").encode())
    print(f"Entries added {len(entries)}, external entry/site pairs added {sites.total()}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("before", "after", "output"):
        parser.add_argument("--" + option, type=Path, required=True)
    compare(**vars(parser.parse_args()))
