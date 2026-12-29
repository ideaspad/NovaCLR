"""Compare two TASK-053 worklists against the current, independently replayed index."""
import argparse
from collections import Counter, defaultdict
import csv
import json
from pathlib import Path

from assign import KEY as FIELDS, digest

PRIORITY = {f"TASK-{n:03d}" for n in range(24, 34)}
INDEX = Path(__file__).resolve().parents[3] / "tests/compat/coverage/evidence.csv"


def checked_rows(path, expected):
    if digest(path) != expected:
        raise ValueError(f"digest mismatch: {path}")
    with path.open(encoding="utf-8", newline="") as stream:
        for row in csv.DictReader(stream):
            key = tuple(row[field] for field in FIELDS)
            if not all(key) or row["scope"] not in {"public", "protected"}:
                raise ValueError(f"malformed member: {row}")
            yield key, row


def missing(folder, summary):
    rows = {}
    for key, row in checked_rows(folder / "members.csv", summary["missing_members_sha256"]):
        if key in rows:
            raise ValueError(f"duplicate declaration: {key}")
        rows[key] = row
    for scope in ("public", "protected"):
        if sum(row["scope"] == scope for row in rows.values()) != summary[scope + "_without_managed_index"]:
            raise ValueError(f"wrong {scope} missing count")
    priority = sum(row["task"] in PRIORITY for row in rows.values())
    if priority != summary["priority_without_managed_index"]:
        raise ValueError("wrong priority missing count")
    return rows


def managed_witnesses(evidence, expected):
    """Group call-site evidence by declaration, never by runtime implementation."""
    managed = defaultdict(list)
    for key, row in checked_rows(evidence, expected):
        if row["level"] != "MANAGED_CASE":
            continue
        witnesses = managed[key]
        if witnesses and any(witnesses[0][field] != row[field] for field in ("task", "scope")):
            raise ValueError(f"conflicting managed witnesses: {key}")
        witnesses.append(row)
    return managed


def compare(previous, current, evidence):
    old, new = [json.loads((folder / "summary.json").read_bytes()) for folder in (previous, current)]
    if old["reference_pack"] != new["reference_pack"]:
        raise ValueError("reference pack changed")
    before = missing(previous, old)
    after = missing(current, new)
    if after.keys() - before.keys():
        raise ValueError("new gaps require a separate regression review")
    for key, row in after.items():
        if any(row[field] != before[key][field] for field in ("task", "scope", "specialty")):
            raise ValueError(f"declaration reassigned: {key}")
    managed = managed_witnesses(evidence, new["evidence_sha256"])
    for key in managed:
        if key in after:
            raise ValueError(f"indexed member still missing: {key}")
    indexed = Counter(rows[0]["scope"] for rows in managed.values())
    for scope, field in (("public", "managed_keys"), ("protected", "protected_managed_keys")):
        missing_field = scope + "_without_managed_index"
        growth = old[missing_field] - new[missing_field]
        if indexed[scope] != new.get(field, 0) or indexed[scope] != old.get(field, 0) + growth:
            raise ValueError(f"inconsistent {scope} managed counts")
    counts = Counter(row["task"] for row in before.values())
    left = Counter(row["task"] for row in after.values())
    added = []
    for key in sorted(before.keys() - after.keys()):
        row = before[key]
        witnesses = managed.get(key)
        if not witnesses or any((w["scope"], w["task"]) != (row["scope"], row["task"])
                                or not all(w[name] for name in ("source", "caller", "site")) for w in witnesses):
            raise ValueError(f"missing or inconsistent managed witness: {key}")
        added.append(dict(witnesses[0], previous_evidence=row["evidence"], witnesses=len(witnesses)))
    tasks = [{"task": task, "before": counts[task], "added": counts[task] - left[task],
              "remaining": left[task]} for task in sorted(counts.keys() | PRIORITY)]
    return tasks, added


def write(path, rows, fields):
    with path.open("x", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fields, lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--previous", type=Path, required=True)
    parser.add_argument("--current", type=Path, required=True)
    parser.add_argument("--evidence", type=Path, default=INDEX)
    parser.add_argument("--out", type=Path, required=True)
    options = parser.parse_args()
    tasks, added = compare(options.previous, options.current, options.evidence)
    selected = [row for row in added if row["task"] in PRIORITY]
    options.out.mkdir(parents=True)
    write(options.out / "comparison.csv", tasks, list(tasks[0]))
    with options.evidence.open(encoding="utf-8", newline="") as stream:
        fields = next(csv.reader(stream)) + ["previous_evidence", "witnesses"]
    write(options.out / "added.csv", added, fields)
    write(options.out / "added-024-033.csv", selected, fields)
    print(f"New managed declarations: {len(added)}, priority: {len(selected)}")


if __name__ == "__main__":
    main()
