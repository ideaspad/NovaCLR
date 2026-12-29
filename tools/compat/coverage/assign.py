"""TASK-049 stage 1: assign public declarations and index exact TASK-016 test keys."""

import argparse
from collections import Counter, defaultdict
import csv
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from owners import owner
from review import review, SPECIAL_CHECKS

ROOT = Path(__file__).resolve().parents[3]
BASE = ROOT / "tests/compat/surface"
INTRINSICS = ROOT / "tests/compat/intrinsics/verify.py"
TOTAL = 52442
ASSEMBLIES = 167
PACK = "Microsoft.NETCore.App.Ref"
PACK_VERSION = "10.0.14"
SDK = "10.0.403"
PROBE = "3da0def8d700ead355e753b373901d517db98c9882936208013ccdfb51422e88"
KINDS = ("constructor", "method", "property", "event", "field")
KEY = ("assembly_identity", "type", "kind", "name", "signature")
PRIMITIVES = {2: "Boolean", 8: "Int32", 9: "UInt32"}


def require(value, reason):
    if not value:
        raise ValueError(reason)


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def bindings(lines):
    # TASK-016's InspectBindings verifies neutral culture, assembly flags and tokens.
    # Only these primitive, non-generic static signatures are portable across modules.
    rows = {}
    for line in lines:
        if not line.startswith(("System.Runtime ", "System.Memory ")):
            continue
        assembly, version, token, qualified, blob = line.split()
        require(version == "10.0.0.0", "unexpected AssemblyRef version")
        identity = f"{assembly}, Version={version}, Culture=neutral, PublicKeyToken={token.lower()}"
        type_name, name = qualified.rsplit(".", 1)
        raw = bytes.fromhex(blob)
        require(len(raw) >= 4 and raw[0] == 0 and raw[1] == len(raw)-3 and
                all(b in PRIMITIVES for b in raw[2:]), "unexpected MemberRef signature")
        parameters = ",".join(PRIMITIVES[b] for b in raw[3:])
        signature = f"cc=00 arity=0 required={raw[1]} ({parameters})->{PRIMITIVES[raw[2]]}"
        key = identity, type_name, "method", name, signature
        require(key not in rows, "duplicate MemberRef")
        rows[key] = blob
    require(len(rows) == 28, "incomplete MemberRef inventory")
    return rows


def oracle():
    result = subprocess.run([sys.executable, "-B", INTRINSICS, "--reference-only"], cwd=ROOT,
                            check=True, timeout=360, stdout=subprocess.PIPE)
    lines = result.stdout.decode("utf-8", errors="replace").splitlines()
    require(f"SDK {SDK}" in lines and f"IntrinsicProbe.dll {PROBE}" in lines and
            "Microsoft .NET 10.0.14 intrinsics 28 wrappers 1792 rows" in lines,
            "unexpected TASK-016 reference build")
    return bindings(lines)


def check_input(folder):
    summary = json.loads((folder / "summary.json").read_text(encoding="utf-8"))
    require((summary["pack"], summary["version"], summary["sdk"], summary["tfm"]) ==
            (PACK, PACK_VERSION, SDK, "net10.0"), "reference version drift")
    require(summary["counts"]["members"] == TOTAL and summary["assemblies"] == ASSEMBLIES,
            "denominator drift")
    require(summary == json.loads((BASE / "summary.json").read_text(encoding="utf-8")),
            "unknown surface baseline")
    for name, field in (("assemblies.csv", "assemblies_csv_sha256"),
                        ("surface.jsonl", "surface_jsonl_sha256")):
        require(digest(folder / name) == summary[field], f"changed {name}")
    with (folder / "assemblies.csv").open(encoding="utf-8", newline="") as stream:
        assemblies = {r["assembly"]: r for r in csv.DictReader(stream)}
    require(len(assemblies) == ASSEMBLIES, "assembly count drift")
    return assemblies


def member_key(identity, item, seen):
    key = (identity, item["type"], item["kind"], item["name"], item["signature"])
    require(key not in seen, f"duplicate declaration {key}")
    seen.add(key)
    return key


def write_csv(path, header, rows):
    with path.open("x", encoding="utf-8", newline="") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(header)
        writer.writerows(rows)


def task(number):
    return f"TASK-{number:03d}"


def statistics(counts):
    total = sum(counts[k] for k in KINDS)
    return [*(counts[k] for k in KINDS), total, counts["indexed"], total-counts["indexed"]]


def assign(folder, output, cases):
    assemblies = check_input(folder)
    identities, seen, matched = {}, set(), {}
    by_assembly = defaultdict(Counter)
    groups = defaultdict(Counter)
    reviewed = Counter()
    special = Counter()
    tasks = {i: Counter() for i in range(24, 52)}
    descriptions = (ROOT / "docs/tasks/TASKS.md").read_text(encoding="utf-8")
    for number in tasks:
        require(re.search(f"^## {task(number)} ", descriptions, re.MULTILINE),
                f"missing task {number}")
    with (folder / "surface.jsonl").open(encoding="utf-8") as source, (
            output / "members.csv").open("x", encoding="utf-8", newline="") as stream:
        details = csv.writer(stream, lineterminator="\n")
        details.writerow([*KEY, "task", "index", "case_task", "review_area"])
        for line in source:
            item = json.loads(line)
            assembly, kind = item["assembly"], item["kind"]
            if kind == "assembly":
                baseline = assemblies[assembly]
                require(assembly not in identities and item["sha256"] == baseline["sha256"],
                        "duplicate or changed assembly")
                identities[assembly] = item["identity"]
                continue
            if kind not in KINDS:
                continue
            key = member_key(identities[assembly], item, seen)
            number = owner(item)
            area = ""
            if number == 49:
                number, area = review(item)
                reviewed[assembly, item["type"].partition("+")[0], task(number), area] += 1
                if number == 49:
                    require(area in SPECIAL_CHECKS or area == "UNCLASSIFIED", "unknown special check")
                    special[area] += 1
            namespace = item["type"].partition("+")[0].rpartition(".")[0]
            indexed = key in cases
            if indexed:
                require(item["blob"] == cases[key], "MemberRef/MethodDef signature mismatch")
                matched[key] = [item["blob"], task(number), "TASK-016"]
            by_assembly[assembly][kind] += 1
            for counts in (tasks[number], groups[assembly, namespace, number]):
                counts[kind] += 1
                if indexed:
                    counts["indexed"] += 1
            details.writerow([*key, task(number), "CASE_INDEXED" if indexed else "NOT_RUN",
                              "TASK-016" if indexed else "", area])
    require(set(assemblies) == set(identities), "missing assembly")
    for assembly, baseline in assemblies.items():
        require(all(by_assembly[assembly][k] == int(baseline[k]) for k in KINDS),
                f"declaration drift in {assembly}")
    require(len(seen) == TOTAL and sum(c[k] for c in tasks.values() for k in KINDS) == TOTAL,
            "denominator drift")
    require(matched.keys() == cases.keys() and len(matched) == 28, "unmatched TASK-016 reference")
    require(reviewed.total() == 3512 and len(reviewed) == 490, "review inventory drift")
    require(sum(tasks[49][k] for k in KINDS) == special.total(), "unassigned specialty")
    write_csv(output / "review.csv", ["assembly", "outer_type", "task", "area", "declarations"],
              ([*key, count] for key, count in sorted(reviewed.items())))
    checks = {**SPECIAL_CHECKS, "UNCLASSIFIED": "逐项人工复核后给出任务和验证边界"}
    write_csv(output / "specialties.csv", ["area", "declarations", "status", "planned_check"],
              ([key, special[key], "NOT_RUN", check] for key, check in sorted(checks.items())))
    columns = [*KINDS, "declarations", "case_indexed", "not_run"]
    write_csv(output / "tasks.csv", ["task", *columns],
              ([task(n), *statistics(c)] for n, c in tasks.items()))
    write_csv(output / "groups.csv", ["assembly", "namespace", "task", *columns],
              ([a, ns, task(n), *statistics(c)] for (a, ns, n), c in sorted(groups.items())))
    write_csv(output / "intrinsics.csv", [*KEY, "blob", "task", "case_task"],
              ([*key, *values] for key, values in sorted(matched.items())))
    print(f"{TOTAL} declarations, {len(groups)} groups, TASK-049 specialties={special.total()}, "
          f"unclassified={special['UNCLASSIFIED']}, "
          f"TASK-016 case index={len(matched)}, NOT_RUN={TOTAL-len(matched)}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--surface", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    require(not args.out.exists(), "output already exists")
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        staged = Path(tmp) / "coverage"
        staged.mkdir()
        assign(args.surface, staged, oracle())
        staged.rename(args.out)


if __name__ == "__main__":
    try:
        main()
    except (KeyError, ValueError, OSError, subprocess.SubprocessError) as error:
        if getattr(error, "stdout", None):
            print(error.stdout.decode("utf-8", errors="replace"), file=sys.stderr)
        sys.exit(f"TASK-049 rejected: {error}")
