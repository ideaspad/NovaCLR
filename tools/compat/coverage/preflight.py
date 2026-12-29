"""TASK-053. Build a member-level worklist from validated TASK-049 inventories.

This command audits indexed evidence. It cannot grant release approval.
"""
import argparse
from collections import Counter, defaultdict
import csv
import json
from pathlib import Path
import re
import sys
import tempfile

from assign import KEY, PACK_VERSION, check_input, digest, require, task, write_csv
from evidence import (TESTS, SUITES, SUITE_COUNTS, archives, family_input, inventory, select, traced_sites,
                      validate_array, validate_linq, validate_string)
import priority
import replay


def read_rows(path, delimiter=","):
    with path.open(encoding="utf-8", newline="") as stream:
        return list(csv.DictReader(stream, delimiter=delimiter))


def classify(rows, inventories):
    levels = {"MANAGED_CASE": set(), "COMPONENT_CASE": set(), "REFERENCE_ONLY": set()}
    sources = {source: (level, task(number)) for level, number, source in SUITES.values()}
    suites = {entry[2]: suite for suite, entry in SUITES.items()}
    expected = {source: SUITE_COUNTS[suite] for source, suite in suites.items()}
    sites = traced_sites()
    seen = set()
    for row in rows:
        scope, level, source = row["scope"], row["level"], row["source"]
        key = tuple(row[field] for field in KEY)
        require(scope in inventories and key in inventories[scope], "unrecognized declaration")
        require(inventories[scope][key][0] == row["task"], "owner changed")
        require(sources.get(source) == (level, row["case_task"]), "evidence source mismatch")
        suite = suites[source]
        require((scope == "protected" and (level == "REFERENCE_ONLY" or
                                              suite in ("priority", "base_refs", "delegate_protected"))) or
                (scope == "public" and level != "REFERENCE_ONLY" and suite != "base_refs"), "invalid scope")
        require((source, key) not in seen, "duplicate source and member")
        if suite in sites:
            priority.check_claim(row, sites[suite])
            if row["kind"] == "field":
                priority.check_storage(row["opcode"], inventories[scope][key][3])
        elif suite == "linq_exec":
            require(row["member_ref"] == row["name"] and row["call_signature"] == row["signature"],
                    "LINQ call mismatch")
            validate_linq(dict(row, suite="linq_exec", op=row["opcode"]))
        elif suite != "intrinsics":
            # A source exchange can preserve every suite count. Verify both
            # the declaring key and the tested operation at the recorded site.
            name, signature = row["name"], row["signature"]
            if row["kind"] == "property":
                calling = {"cc=28 ": "cc=20 ", "cc=08 ": "cc=00 "}.get(signature[:6])
                require(calling is not None, "invalid property convention")
                name, signature = "get_" + name, calling + signature[6:]
            require(row["member_ref"] == name and row["call_signature"] == signature,
                    "case call mismatch")
            call = dict(row, suite=suite, name=name, signature=signature, op=row["opcode"])
            require(select(call), "wrong case operation")
            if suite == "array_ops":
                validate_array(call)
            elif suite == "dynamic_strings":
                validate_string(call)
        seen.add((source, key))
        levels[level].add(key)
    require({source for source, _ in seen} == set(sources), "missing suite")
    require(Counter(source for source, _ in seen) == expected, "suite declaration drift")
    return levels


def check_sdk(reports):
    original, extra, values = reports
    require(original["strict"] is True and original["cases"] == 17 and
            original["counts"] == {"passed": 17},
            "failed installed language baseline")
    require(original["reference_sha256"] == digest(TESTS / "csharp14/reference.json") and
            original["baseline_sha256"] == digest(TESTS / "language_host/baseline.tsv"),
            "different language baseline")
    provenance = ("package_sha256", "package_inputs_sha256", "package_base_commit")
    package = tuple(original[key] for key in provenance)
    if any(value is not None for value in package):
        require(all(isinstance(value, str) and re.fullmatch(f"[0-9a-f]{{{size}}}", value)
                    for value, size in zip(package, (64, 64, 40))), "invalid package identity")
    expected = values["installation_sha256"]
    require(set(expected) == {"lib/novaclr.lib", "include/novaclr.h"} and
            all(re.fullmatch("[0-9a-f]{64}", v) for v in expected.values()), "invalid install hashes")
    for report in reports:
        require(report["accepted"] is True and report["backend"] == "interpreter" and
                report["subject"] == "NovaCLR installed C ABI v1", "wrong execution subject")
    require(set(extra["suites"]) == {"statics", "dynamic_strings", "typed_handlers"},
            "missing extra replay")
    for suite in extra["suites"].values():
        require(type(suite["returncode"]) is int and suite["returncode"] == 0, "failed extra case")
    require(set(values["suites"]) == {"static_refs", "struct_exec", "number_exec", "array_ops"},
            "missing value replay")
    require(set(extra["suites"]["typed_handlers"]["fixture_sha256"]) == {"fixture.dll", "fault.dll"},
            "missing fault fixture")
    expected_cases = {
        "array_ops": {"arrays"},
        "number_exec": {"numbers", "finite", "invalid", "ledger"},
        "static_refs": {"arrays", "broken", "classes", "closures", "delegates", "mixed", "strings", "twins"},
        "struct_exec": {"full"},
    }
    for name, suite in values["suites"].items():
        require(set(suite["cases"]) == expected_cases[name], "missing value cases")
        for case in suite["cases"].values():
            require(case["accepted"] is True and type(case["returncode"]) is int and
                    case["returncode"] == 0, "failed value case")
    for result in (original, *extra["suites"].values(), *values["suites"].values()):
        require(result["accepted"] is True, "failed SDK replay")
        require(tuple(result[key] for key in provenance) == package, "different SDK packages")
        require(all(result["inputs_sha256"][k] == v for k, v in expected.items()),
                "different SDK installations")
    return expected


def decode_gaps(rows):
    require(len(rows) == len({row["encoding"] for row in rows}) == 203, "IL denominator drift")
    require(all(row["decode_status"] in ("0", "5") for row in rows), "invalid decode result")
    column = PACK_VERSION + "_static"
    require(all(row[column].isdecimal() for row in rows), "invalid IL site count")
    require(sum(int(row[column]) for row in rows) == 2851785, "IL site count drift")
    return {r["opcode"]: int(r[column]) for r in rows if r["decode_status"] != "0"}


def write_worklists(stage, missing):
    """Split by owning task without losing overloads or conflating evidence levels."""
    fields = ["task", "specialty", "scope", "evidence", *KEY]
    members = sorted(missing)
    seen = set()
    groups = defaultdict(list)
    for row in members:
        require(len(row) == len(fields), "invalid worklist columns")
        owner = row[0]
        require(re.fullmatch(r"TASK-[0-9]{3}", owner), "invalid task name")
        identity = tuple(row[4:])
        require(identity not in seen, "duplicate worklist member")
        seen.add(identity)
        groups[owner].append(row)
    write_csv(stage / "members.csv", fields, members)
    folder = stage / "by-task"
    folder.mkdir()
    totals = []
    for owner, rows in groups.items():
        path = folder / (owner + ".csv")
        write_csv(path, fields, rows)
        totals.append((owner, len(rows), digest(path)))
    write_csv(folder / "index.csv", ["task", "count", "sha256"], totals)
    priority = [row for row in members if "TASK-024" <= row[0] <= "TASK-033"]
    write_csv(stage / "TASK-024-033.csv", fields, priority)
    return len(priority)


def audit(surface, family, out):
    check_input(surface)
    family_input(family)
    # A current declaration key can still point to an obsolete fixture.
    archives()
    replay.archived()
    inventories = {"public": inventory(surface / "surface.jsonl", False)[0],
                   "protected": inventory(family / "protected.jsonl", True)[0]}
    index = TESTS / "coverage/evidence.csv"
    levels = classify(read_rows(index), inventories)
    gaps = decode_gaps(read_rows(TESTS / "typed_decode/coverage.tsv", "\t"))
    reports = [TESTS / "typed_sdk" / (name + "-summary.json")
               for name in ("installed", "extra", "values")]
    installation = check_sdk([json.loads(p.read_bytes()) for p in reports])
    managed, component, reference = (levels[k] for k in
                                     ("MANAGED_CASE", "COMPONENT_CASE", "REFERENCE_ONLY"))
    missing = []
    by_task = Counter()
    for scope, members in inventories.items():
        for key, (owner, area, _, _) in sorted(members.items()):
            if key in managed:
                continue
            if scope == "public":
                label = "COMPONENT_ONLY" if key in component else "NO_CASE_INDEX"
            else:
                label = "REFERENCE_ONLY" if key in reference else "NO_CASE_INDEX"
            missing.append([owner, area, scope, label, *key])
            by_task[(owner, scope, label)] += 1
    out.parent.mkdir(parents=True, exist_ok=True)
    require(not out.exists(), "output already exists")
    with tempfile.TemporaryDirectory(dir=out.parent) as temp:
        stage = Path(temp) / "review"
        stage.mkdir()
        priority_missing = write_worklists(stage, missing)
        write_csv(stage / "counts.csv", ["task", "scope", "evidence", "count"],
                  [(*key, count) for key, count in sorted(by_task.items())])
        report = {
            "scope": "case index, IL decode and installed interpreter replay only",
            "reference_pack": PACK_VERSION, "installation_sha256": installation,
            "evidence_sha256": digest(index), "missing_members_sha256": digest(stage / "members.csv"),
            "managed_keys": len(managed & inventories["public"].keys()),
            "protected_managed_keys": len(managed & inventories["protected"].keys()),
            "component_keys": len(component),
            "shared_keys": len(managed & component), "reference_only_keys": len(reference - managed),
            "public_without_managed_index": len(inventories["public"].keys() - managed),
            "protected_without_managed_index": len(inventories["protected"].keys() - managed),
            "priority_without_managed_index": priority_missing,
            "unrecognized_encodings": gaps, "release_approval": None,
        }
        (stage / "summary.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n",
                                            encoding="utf-8")
        stage.rename(out)
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("surface", "family", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    try:
        result = audit(args.surface, args.family, args.out)
    except (OSError, ValueError, TypeError, KeyError, csv.Error) as error:
        print(f"Invalid evidence: {error}", file=sys.stderr)
        return 1
    print(json.dumps(result, sort_keys=True))
    return 3 if (result["public_without_managed_index"] or
                 result["protected_without_managed_index"] or result["unrecognized_encodings"]) else 0


if __name__ == "__main__":
    sys.exit(main())
