"""Rebuild ninth-batch Priority source categories from pinned declaration keys and real captures.

Run at the checkout root with --index PATH_TO_FIRST_LEDGER --previous OLD_PRIORITY
--prefer IL_FIRST_AUDIT --probe REMOVAL_PRIORITY --out NEW. No host is run. The
original ledger contributes static keys, not its old load or execution verdicts.
"""
import argparse
from collections import Counter, defaultdict
import csv
from pathlib import Path
import shutil
import sys
import tempfile

sys.path.insert(0, str(Path.cwd() / "tests/compat/bcl_audit"))
import test_priority_transitions as delta
from linked_events import LinkedFrame, parse_events
from mixed_counts import ITEM, bindings_for, direct_visits
from report import (ARCHIVE, KEY, VB, baseline, digest, managed_witnesses, observed_paths,
                    priority, read_dispatch, require, rows)

EVIDENCE = Path("docs/evidence")
ARCHIVED = EVIDENCE / "bcl-signed"
MODULES = {delta.CORE_SHA: "System.Private.CoreLib",
           "578203d4915aa43283a3d6fa1083f4b80f333ef544e39ff0fcfdada1b7499a7d": VB}
COLUMNS = ["task", "scope", *KEY, "indexed", "module", "tokens", "static"]
GROUPS = ("declared", "NATIVE", "ORIGINAL", "overlap", "UNKNOWN")
COUNT_FIELDS = [*GROUPS, "review_managed_body", "review_boundary"]


def write(path, fields, records):
    with path.open("x", newline="", encoding="utf-8") as output:
        writer = csv.DictWriter(output, fields, lineterminator="\n")
        writer.writeheader()
        writer.writerows(records)


def managed(folder, priority_hash):
    # Preserve definition identity across modules. A service, throw or return
    # is never a separate original invocation. Legacy rows denote one return.
    direct, nested = Counter(), Counter()
    for root in parse_events(delta.read(folder)):
        calls = (event.row for event in root.events() if event.event == "enter") if isinstance(
            root, LinkedFrame) else [root]
        for row in calls:
            counts = direct if row[1] == priority_hash else nested
            counts[MODULES[row[5]], row[6]] += 1
    return direct, nested


def native(index, trace):
    evidence = managed_witnesses(ARCHIVE / "evidence.csv",
                                 baseline.read_json(ARCHIVE / "preflight-summary.json")["evidence_sha256"])
    results = []
    for decl in index:
        sites = evidence.get(tuple(decl[k] for k in KEY), ())
        require(bool(sites) == bool(int(decl["indexed"])), "case index drift")
        handlers = set()
        for item in sites:
            if item["source"] != "compat_priority":
                continue
            binding = priority.binding(*(item[k] for k in ("assembly_identity", "type", "member_ref",
                                                          "call_signature", "instantiation")))
            site = item["caller"], item["site"], item["opcode"], binding
            for names, _ in trace.get(site, {}).values():
                handlers.update(names)
        results.append(handlers)
    return results


def native_after(index, old, probe, work):
    # read_dispatch also checks the pinned caller, reference cases, trace and success log.
    for name in ("Priority.dll", "cases.tsv", "trace.tsv"):
        shutil.copyfile(old / name, work / name)
    for name in ("audit.tsv", "audit.log"):
        shutil.copyfile(probe / name, work / name)
    return native(index, read_dispatch(work)[0])


def process(args, out):
    old, new = args.previous, args.probe
    require(digest(args.index) == "1d93f9490eb08a7463e4808fb084d65f613b8f3d09dfd90932822a659b99c5fd",
            "expected original TASK-054 declaration inventory")
    require(args.prefer.resolve() != new.resolve(), "expected separate audit runs")
    for name in ("audit.log", "audit.tsv", "managed.tsv"):
        require(digest(args.prefer / name) == digest(new / name), "preference/removal mismatch " + name)
    delta.compare(old, new, delta.CHOICES)
    index = list(rows(args.index))
    before_native = native(index, read_dispatch(old)[0])
    with tempfile.TemporaryDirectory(dir=out.parent) as scratch:
        after_native = native_after(index, old, new, Path(scratch))
    image = digest(old / "Priority.dll")
    before_direct, before_nested = managed(old, image)
    after_direct, after_nested = managed(new, image)
    # The declaration index picks one representative MemberRef. The same
    # generic property also has native calls with other closed arguments.
    methods, _ = delta.declarations()
    bindings, _ = bindings_for(methods)
    visits, calls = direct_visits(old, bindings)
    retained = Counter()
    for site, (token, element, handler) in calls.items():
        if token == ITEM and element != "Int32":
            retained[handler] += visits[site]
    before, after = defaultdict(Counter), defaultdict(Counter)
    table, changes = [], []
    for record, prior, current in zip(index, before_native, after_native, strict=True):
        row = {key: record[key] for key in COLUMNS}
        node = row["module"], row["tokens"]
        if node == (MODULES[delta.CORE_SHA], ITEM):
            require(retained and not current, "unexpected Int32 or missing other receiver")
            current.update(retained.keys())
        for result, label, handlers, direct, nested in (
                (before, "before", prior, before_direct, before_nested),
                (after, "after", current, after_direct, after_nested)):
            original = row["kind"] != "field" and (direct[node] or nested[node])
            routes = observed_paths(row["static"], handlers, original)
            row[label] = "+".join(routes)
            counts = result[row["task"]]
            counts.update(routes)
            counts["declared"] += 1
            counts["overlap"] += int(len(routes) > 1)
            if handlers:
                # The original static classification separates ordinary IL
                # from flagged intrinsics, accessors and other VM boundaries.
                require(record["candidate"] in COUNT_FIELDS[-2:], "unclassified native handler")
                counts[record["candidate"]] += 1
        row["handler_ids"] = " ".join(sorted(current))
        if node[0] == MODULES[delta.CORE_SHA] and node[1] in methods:
            require(tuple(row[k] for k in ("task", "type", "name", "signature")) ==
                    tuple(methods[node[1]][k] for k in ("task", "type", "name", "signature")),
                    "changed declaration signature")
            require(prior == {methods[node[1]]["handler"]} and not before_direct[node],
                    "incorrect prior handler")
            changes.append(dict(row, direct=after_direct[node], nested_before=before_nested[node],
                                nested_after=after_nested[node], retained=sum(retained.values())
                                if node[1] == ITEM else 0, prior_handler=next(iter(prior))))
        else:
            require(row["before"] == row["after"] and prior == current, "unrelated declaration changed")
        table.append(row)

    require(digest(ARCHIVED / "by-task.csv") ==
            "9d27b4161fee755dcb35bfe0e0f8f9a0a0edabf0e36a0289ada74d6e9daf69e6",
            "prior task inventory changed")
    prior_tasks = {r["task"]: r for r in rows(ARCHIVED / "by-task.csv")}
    total = prior_tasks.pop("TOTAL")
    require(before.keys() == prior_tasks.keys() == after.keys(), "task set mismatch")
    for task, expected in prior_tasks.items():
        require(all(before[task][field] == int(expected[field]) for field in GROUPS), "prior drift " + task)
    old_totals = sum(before.values(), Counter())
    new_totals = sum(after.values(), Counter())
    require(all(old_totals[k] == int(total[k]) for k in GROUPS), "old Priority totals drift")
    require((old_totals["review_managed_body"], old_totals["review_boundary"]) == (13209, 6784),
            "previous candidate counts")
    require(set(after_direct + after_nested) - set(before_direct + before_nested) ==
            {(r["module"], r["tokens"]) for r in changes if r["before"] == "NATIVE"},
            "unexpected new original definitions")
    require(len(changes) == len(methods) == len({r["tokens"] for r in changes}) and
            sum(r["direct"] for r in changes) == 3417, "unexpected migration set")
    fields = list(table[0])
    write(out / "declarations.csv", fields, table)
    write(out / "changes.csv", list(changes[0]), changes)
    write(out / "by-task.csv", ["task", *COUNT_FIELDS],
          ({"task": task, **{k: after[task][k] for k in COUNT_FIELDS}} for task in sorted(after)))
    write(out / "totals.csv", ["capture", *COUNT_FIELDS],
          ({"capture": label, **counts} for label, counts in (("prior", old_totals), ("removed", new_totals))))
    with (out / "outputs.sha256").open("x", encoding="utf-8", newline="\n") as log:
        for file in sorted(out.glob("*.csv")):
            print(digest(file), file.name, sep="  ", file=log)
    print("Priority only", new_totals)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("index", "previous", "prefer", "probe", "out"):
        parser.add_argument("--" + flag, type=Path, required=True)
    args = parser.parse_args()
    require(not args.out.exists(), "output already exists")
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as temp:
        folder = Path(temp) / "ledger"
        folder.mkdir()
        process(args, folder)
        folder.rename(args.out)
