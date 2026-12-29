"""Split an existing direct-call worklist without granting direct credit."""
import argparse
from collections import Counter
import csv
import hashlib
import io
import json
from pathlib import Path

from replay import replay, require
from verify import digest


def declaration(row):
    assembly, owner, name, primitive, enum, _flags, _raw = row
    if enum:
        signature = f"valuetype [{assembly.partition(',')[0]}]{enum}"
    else:
        signature = "String" if primitive == "NullReference" else primitive
    return assembly, owner, name, signature


def classify(rows, inventory, entries):
    literals = {}
    for i, item in enumerate(inventory):
        key = declaration(item)
        simple = (key[0].partition(",")[0], *key[1:3])
        require(key not in literals and simple in entries, "unpaired literal")
        literals[key] = (entries[simple], f"Fields{i // 96:03}::F{i % 96:03}")
    require(len(set(literals.values())) == len(entries) == len(literals), "literal cardinality")
    constants, other = [], []
    seen = set()
    for row in rows:
        key = tuple(row[k] for k in ("assembly_identity", "type", "name", "signature"))
        identity = (row["kind"], *key)
        require(identity not in seen, "duplicate declaration")
        seen.add(identity)
        if row["kind"] == "field" and key in literals:
            require(row["scope"] == "public", "literal visibility")
            inline, method = literals[key]
            constants.append(dict(row, inline=inline, reflection=method))
        else:
            other.append(row)
    require(len(constants) == len(literals), "incomplete literal intersection")
    return constants, other


def partition(run, inline, worklist, output):
    gate = json.loads((worklist / "summary.json").read_bytes())
    basis = (worklist / "members.csv").read_bytes()
    require(hashlib.sha256(basis).hexdigest() == gate["missing_members_sha256"], "worklist digest")
    require(gate["reference_pack"] == "10.0.14", "reference version")
    rows = list(csv.DictReader(io.StringIO(basis.decode("utf-8"), newline="")))
    for scope in ("public", "protected"):
        require(sum(r["scope"] == scope for r in rows) == gate[scope + "_without_managed_index"],
                scope + " count")
    require(all(r["scope"] in ("public", "protected") for r in rows), "scope")
    report = json.loads((inline / "summary.json").read_bytes())
    for name in ("Inline.dll", "fields.tsv", "cases.tsv"):
        require(digest(inline / name) == report["files"][name], name)
    replay(run, inline / "fields.tsv", report["hosts"])
    inventory = [s.split("\t") for s in (run / "inventory.tsv").read_text(encoding="utf-8").splitlines()]
    entries = {}
    for line in (inline / "fields.tsv").read_text(encoding="utf-8").splitlines():
        method, assembly, owner, name = line.split("\t")
        entries[assembly, owner, name] = method
    require(report["literal_fields"] == len(entries) == len(inventory), "inline count")
    expected = [f"PASS InlineCases::F{i:05d} 5" for i in range(len(entries))]
    count = len(entries) * 5
    expected.append(f"NovaCLR priority methods={len(entries)} rows={count} exceptions=0")
    require(report["rows_per_host"] == count, "inline rows")
    for host in ("native", "plain"):
        require((inline / (host + ".log")).read_text(encoding="utf-8").splitlines() == expected,
                host + " inline results")
    constants, other = classify(rows, inventory, entries)
    tasks = [f"TASK-{i:03d}" for i in range(24, 52)]
    total = Counter(r["task"] for r in rows)
    literal = Counter(r["task"] for r in constants)
    remain = Counter(r["task"] for r in other)
    require(set(total).issubset(tasks) and total == literal + remain, "task partition")
    require(sum(total[k] for k in tasks[:10]) == gate["priority_without_managed_index"], "priority total")
    summary = {
        "worklist_sha256": digest(worklist / "summary.json"),
        "reflection_sha256": digest(run / "summary.json"),
        "inline_sha256": digest(inline / "summary.json"),
        "direct_credits_added": 0,
        "without_managed_index": len(rows),
        "verified_public_literals": len(constants),
        "other_declarations": len(other),
        "other_by_kind": dict(sorted(Counter(r["kind"] for r in other).items())),
        "by_task": {k: {"without_index": total[k], "verified_literals": literal[k],
                       "other": remain[k]} for k in tasks},
    }
    output.mkdir(parents=True)
    for name, data in (("constants", constants), ("other", other)):
        with (output / (name + ".csv")).open("w", encoding="utf-8", newline="") as stream:
            columns = list(rows[0]) + (["inline", "reflection"] if name == "constants" else [])
            writer = csv.DictWriter(stream, fieldnames=columns, lineterminator="\n")
            writer.writeheader()
            writer.writerows(data)
    summary["files"] = {n: digest(output / n) for n in ("constants.csv", "other.csv")}
    (output / "summary.json").write_bytes((json.dumps(summary, indent=2) + "\n").encode("utf-8"))
    print(f"{len(rows)} direct gaps: {len(constants)} public literals, {len(other)} others. No direct credit.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("run", "inline", "worklist", "output"):
        parser.add_argument("--" + option, type=Path, required=True)
    partition(**vars(parser.parse_args()))
