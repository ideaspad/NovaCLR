"""Show which inline probes correspond to open fields. Never change the direct-call index."""
import argparse
from collections import Counter
import csv
import hashlib
import json
from pathlib import Path

from verify import inputs, digest, SURFACE


def reconcile(surface, run, worklist):
    report = json.loads((run / "summary.json").read_bytes())
    gate = json.loads((worklist / "summary.json").read_bytes())
    if report["surface"] != SURFACE or gate["reference_pack"] != "10.0.14":
        raise ValueError("reference pack mismatch")
    for name in ("Inline.dll", "fields.tsv", "cases.tsv"):
        if report["files"][name] != digest(run / name):
            raise ValueError(f"probe input changed: {name}")
    source = surface / "surface.jsonl"
    fields = list(inputs(source))
    identities = {}
    with source.open(encoding="utf8") as stream:
        for line in stream:
            row = json.loads(line)
            if row["kind"] == "assembly":
                if row["assembly"] in identities:
                    raise ValueError("ambiguous reference assembly")
                identities[row["assembly"]] = row["identity"]
    if report["literal_fields"] != len(fields) or report["rows_per_host"] != len(fields) * 5:
        raise ValueError("incomplete probe")
    if report["hosts"]["native"] == report["hosts"]["plain"]:
        raise ValueError("duplicated host")
    expected = [f"PASS InlineCases::F{i:05d} 5" for i in range(len(fields))]
    expected.append(f"NovaCLR priority methods={len(fields)} rows={len(fields)*5} exceptions=0")
    for host in ("native", "plain"):
        if (run / (host + ".log")).read_text(encoding="utf8").splitlines() != expected:
            raise ValueError(f"incomplete {host} replay")
    names = (run / "fields.tsv").read_text(encoding="utf8").splitlines()
    if len(names) != len(fields):
        raise ValueError("incomplete field map")
    lookup = {}
    for i, row in enumerate(fields):
        key = (identities[row["assembly"]], row["type"], row["name"], row["signature"])
        entry = f"F{i:05d}"
        if key in lookup or names[i].split("\t") != [entry, row["assembly"], row["type"], row["name"]]:
            raise ValueError(f"invalid field map: {entry}")
        lookup[key] = entry
    members = (worklist / "members.csv").read_bytes()
    if hashlib.sha256(members).hexdigest() != gate["missing_members_sha256"]:
        raise ValueError("member inventory changed")
    counts, matched = Counter(), set()
    records = list(csv.DictReader(members.decode("utf8").splitlines()))
    for row in records:
        if row["kind"] != "field" or row["scope"] != "public":
            continue
        key = (row["assembly_identity"], row["type"], row["name"], row["signature"])
        if key in lookup:
            if key in matched:
                raise ValueError(f"ambiguous field: {key}")
            matched.add(key)
            counts[row["task"]] += 1
    return {"members_sha256": gate["missing_members_sha256"],
            "inline_summary_sha256": digest(run / "summary.json"),
            "open_fields_with_inline_probe": len(matched),
            "priority_open_fields_with_inline_probe": sum(
                counts[f"TASK-{i:03d}"] for i in range(24, 34)),
            "open_by_task": dict(sorted(counts.items())),
            "direct_credits_added": 0}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("surface", "run", "worklist"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(reconcile(args.surface, args.run, args.worklist), indent=2))
