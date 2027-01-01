"""Summarize disjoint samples from a single library without merging raw observations."""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from clients import digest, require
from compare import classification
from recheck import read, replay


def load(path):
    runs = replay(path)
    data = read(path / "summary.json")
    inputs = read(path / "clients/inputs.json")
    signatures = read(path / "oracle/signatures.json")
    files = inputs["sha256"]
    identity = data["identity"]
    require(all(files[k] == identity[k] for k in ("library", "header"))
            and files["Surface.dll"] == identity["application"], "identity drift")
    control = {key: value for key, value in identity.items() if key != "application"}
    control.update(inventory=data["inventory"], config=inputs["config"], declarations=data["declarations"])
    if "profile" in inputs:
        control["profile"] = inputs["profile"]
    calls = defaultdict(list)
    for run in runs:
        calls[run["case_id"]].append(run)
    rows = {g["member"]["case_id"]: g["member"] for g in signatures}
    require(rows.keys() == calls.keys() and len(rows) == data["selected"], "case denominator")
    matched = {key for key, batch in calls.items()
               if classification(batch) == "MATCH" and all(r["direct_il"] for r in batch)}
    tally = Counter(r["status"] for r in runs)
    require(len(matched) == data["direct_all_match"] and len(runs) == data["calls"]
            and tally == data["runs"] and not tally["DIFFER"], "result mismatch")
    arities = Counter(re.search(r"required=(\d+)", row["signature"])[1] for row in rows.values())
    kinds = Counter(row["kind"] for row in rows.values())
    types = Counter(row["type"] for row in rows.values())
    success = Counter(rows[key]["type"] for key in matched)
    summary = dict(application=identity["application"], summary=digest(path / "summary.json"),
                   wrappers=len(signatures), selected=len(rows), by_arity=arities, by_kind=kinds,
                   by_type=types, direct_all_match_by_type=success, direct_all_match=len(matched),
                   calls=len(runs), runs=tally)
    return control, set(rows), summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("inputs", nargs="+", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    require(len(args.inputs) >= 2, "two or more disjoint batches required")
    batches, seen, outcomes, subject = [], set(), Counter(), None
    for folder in args.inputs:
        control, keys, item = load(folder)
        if subject is None:
            subject = control
        require(control == subject, "different build, configuration, target or inventory")
        require(not seen.intersection(keys), "overlapping declarations")
        seen.update(keys)
        outcomes.update(item["runs"])
        batches.append(item)
    result = dict(subject=subject, batches=batches, selected=len(seen),
                  unselected=subject["declarations"] - len(seen), calls=sum(outcomes.values()),
                  runs=outcomes, direct_all_match=sum(b["direct_all_match"] for b in batches), release=False)
    with args.out.open("x", encoding="utf-8") as output:
        json.dump(result, output, sort_keys=True, indent=2)
    print("selected", len(seen), "calls", result["calls"], "direct_all_match", result["direct_all_match"])


if __name__ == "__main__":
    main()
