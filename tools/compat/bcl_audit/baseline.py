"""TASK-054: reconcile the .32.1 archives without executing a VM or editing evidence."""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import sys

COVERAGE = Path(__file__).resolve().parents[1] / "coverage"
sys.path.insert(0, str(COVERAGE))
from assign import KINDS, PACK, PACK_VERSION, ROOT, SDK, digest, require
from compare_runs import managed_witnesses

# Anchor the archive chain independently of the current SDK or build directory.
PARTITION_SHA256 = "c970f28c1eaa3a7318e2d770ab0151fae70edda6162413e1a180f6cdc7de2ef5"
IL_SHA256 = "bca90388df26ea1a9dccdf02993b74070a857a82ff4c5c5d373604ce3f8a98cd"


def read_json(path, expected=None):
    if expected is not None:
        require(digest(path) == expected, f"archive digest mismatch: {path.name}")
    return json.loads(path.read_bytes())


def totals(path, field):
    counts = Counter()
    with path.open(encoding="utf-8", newline="") as stream:
        for row in csv.DictReader(stream):
            count = int(row[field])
            if field != "count":
                require(count == sum(int(row[k]) for k in KINDS), f"kind totals: {row['task']}")
            require(count >= 0, f"negative count: {path.name}")
            counts[row["task"]] += count
    return counts


def reconcile(declared, indexed, missing, partition):
    rows = partition["by_task"]
    require(set(declared) == set(rows) and not ((set(indexed) | set(missing)) - set(rows)),
            "task set mismatch")
    for task, row in rows.items():
        gap = row["without_index"]
        literals, other = row["verified_literals"], row["other"]
        require(min(literals, other) >= 0 and gap == literals + other == missing[task]
                and declared[task] == indexed[task] + gap, f"task totals: {task}")
    require(partition["direct_credits_added"] == 0, "literal credit")
    require(sum(missing.values()) == partition["without_managed_index"], "missing total")
    require(sum(r["verified_literals"] for r in rows.values()) == partition["verified_public_literals"],
            "literal total")
    require(sum(r["other"] for r in rows.values()) == partition["other_declarations"]
            == sum(partition["other_by_kind"].values()), "nonliteral total")


def baseline(root):
    coverage = root / "coverage"
    priority = root / "priority"
    partition = read_json(priority / "all_literals/partition32.json", PARTITION_SHA256)
    gate = read_json(coverage / "preflight-summary.json", partition["worklist_sha256"])
    reflection = read_json(priority / "all_literals/summary32.json", partition["reflection_sha256"])
    inline = read_json(priority / "literals/summary32.json", partition["inline_sha256"])
    public = read_json(root / "surface/summary.json")
    protected = read_json(coverage / "protected.json")
    il = read_json(root / "il" / f"win-x64-{PACK_VERSION}.json", IL_SHA256)
    require(gate["reference_pack"] == reflection["reference_runtime"] == il["patch"] == PACK_VERSION
            and il["target"] == ".NETCoreApp,Version=v10.0/win-x64"
            and il["novaClrExecution"] == "NOT_RUN", "patch, target or execution mismatch")
    for report in (public, protected):
        require(report["pack"] == PACK and report["version"] == PACK_VERSION and report["sdk"] == SDK
                and report["pack_sha256"] == reflection["pack_sha256"], "reference pack mismatch")
    require(inline["surface"] == public["surface_jsonl_sha256"]
            and reflection["hosts"] == inline["hosts"]
            and inline["literal_fields"] == reflection["fields"] == partition["verified_public_literals"],
            "literal archive mismatch")

    witnesses = managed_witnesses(coverage / "evidence.csv", gate["evidence_sha256"])
    indexed = Counter(rows[0]["task"] for rows in witnesses.values())
    scopes = Counter(rows[0]["scope"] for rows in witnesses.values())
    declared = Counter()
    for scope, report, filename, field, key in (
        ("public", public, "tasks.csv", "declarations", "managed_keys"),
        ("protected", protected, "family-tasks.csv", "total", "protected_managed_keys"),
    ):
        counts = totals(coverage / filename, field)
        require(scopes[scope] == gate[key] and sum(counts.values()) == report["counts"]["members"]
                == scopes[scope] + gate[scope + "_without_managed_index"], f"scope totals: {scope}")
        declared.update(counts)
    missing = totals(coverage / "preflight-counts.csv", "count")
    reconcile(declared, indexed, missing, partition)
    scan = il["scan"]
    require(scan["tables"]["MethodDef"] == scan["il"]["bodies"] + scan["zeroRvaAbstract"]
            + scan["zeroRvaExternal"] + scan["zeroRvaOther"] + scan["nonILWithRva"], "IL method totals")
    return declared, indexed, partition, scan


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--by-task", action="store_true", help="list task totals by nonliteral gaps")
    args = parser.parse_args()
    try:
        declared, indexed, partition, scan = baseline(ROOT / "tests/compat")
    except (ValueError, KeyError, TypeError, OSError, csv.Error) as error:
        print(f"Invalid baseline: {error}", file=sys.stderr)
        return 1
    print(f"dev.20261220.32.1 / win-x64 / {PACK_VERSION} / archived evidence only")
    print(f"declarations={declared.total()} managed_index={indexed.total()} "
          f"unindexed={partition['without_managed_index']} "
          f"verified_literals={partition['verified_public_literals']} "
          f"other={partition['other_declarations']}")
    print(f"implementation_methods={scan['tables']['MethodDef']} IL_bodies={scan['il']['bodies']} "
          f"InternalCall_flags={scan['internalCallFlag']} PInvoke_flags={scan['pInvokeFlag']}")
    print("NovaCLR=NOT_RUN original_IL_hits=UNKNOWN native_replacements=UNKNOWN release=NOT_EVALUATED")
    if args.by_task:
        print("task       declared  indexed  literals    other")
        for task, row in sorted(partition["by_task"].items(), key=lambda x: (-x[1]["other"], x[0])):
            print(f"{task} {declared[task]:9} {indexed[task]:8} {row['verified_literals']:9} {row['other']:8}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
