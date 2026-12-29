"""Diagnose an adjacent pair of Priority captures without running any host.

From the checkout root run python -B tests/compat/bcl_audit/priority_dispatch_diff.py
--before OLD --after NEW --out FRESH. Both directories contain audit.tsv and managed.tsv.
When installed, --ny5-archive DIR opts into the pinned NY5 virtual slots and implicit
fault checks. No untrusted exceptions are inferred from the supplied streams.
groups.csv counts outer transitions, changes.jsonl locates them in the source
streams and omitted.tsv prefixes each unmatched old managed row with its line
number. summary.json records input digests only for streams read through EOF.

Exit 0 for unchanged or structurally additive traces, 1 for discrepancies or incomplete
input. This is a discovery report. It does not check PE bodies, authorize a new original
IL classification, or change any ledger. The host records no argument value, so an
occurrence is an ordinal within a physical call site and entry, never a sample index.
"""
from argparse import ArgumentParser
from collections import Counter
from contextlib import closing
import csv
from difflib import SequenceMatcher
from itertools import zip_longest
import json
from pathlib import Path

from priority_dispatch_rows import APP, CORE_SHA, Capture, Lookahead
from joint_stream import OUTCOME
from joint_pe import check


def aligned(left, right):
    """Pair by the complete physical visit and occurrence, never an unordered bag."""
    a, b = Lookahead(left), Lookahead(right)

    def same(x, y):
        return x and y and x.visit == y.visit and x.occurrence == y.occurrence

    while True:
        x, y = a.peek(), b.peek()
        if not x and not y:
            return
        if not x or not y or same(x, y):
            yield (a.pop() if x else None), (b.pop() if y else None)
        else:
            skip_old, skip_new = same(a.peek(1), y), same(x, b.peek(1))
            if skip_old and not skip_new:
                yield a.pop(), None
            elif skip_new and not skip_old:
                yield None, b.pop()
            else:
                yield a.pop(), b.pop()


def classify(a, b):
    if not b:
        return "OMITTED_VISIT"
    if not a:
        return "EXTRA_VISIT"
    if (a.visit, a.occurrence) != (b.visit, b.occurrence):
        return "VISIT_SHIFT"
    if any(p.code in OUTCOME and not p.root for p in (a, b)):
        return "MISSING_ROOT"
    if a.route == b.route:
        if a.root and a.root.raw != b.root.raw:
            return "TREE_CHANGED"
        return ""
    if not a.route or not b.route:
        return "ADDED_DISPATCH" if b.route else "OMITTED_DISPATCH"
    if a.route[1] != b.route[1]:
        return "DISPATCH_SHIFT"
    if "1000A" in (a.code, b.code):
        return "DELEGATE_CHANGE"
    if a.root:
        return "ROOT_CHANGED" if b.root else "REMOVED_ROOT"
    if b.root:
        return "NEW_ROOT" if b.root.kind == "typed" else "NEW_LEGACY"
    return "NATIVE_ID" if a.code == b.code else "NATIVE_HANDLER"


def first_difference(old, new):
    for i, (a, b) in enumerate(zip_longest(old.raw, new.raw)):
        if a != b:
            return {"before_row": old.first + i if a else None, "before_raw": a.decode() if a else None,
                    "after_row": new.first + i if b else None, "after_raw": b.decode() if b else None}


def group_key(detail):
    route = detail.get("dispatch")
    root = detail.get("root")
    return (*(route[2:4] if route else ("", "")), *(root[5:8] if root else ("", "", "")))


class Report:
    def __init__(self, stream, omitted):
        self.stream = stream
        self.omitted = omitted
        self.lost = 0
        self.counts, self.groups = Counter(), Counter()
        self.candidates = Counter(rows=0, direct=0, nested=0, services=0, root_return=0, root_unwind=0)
        self.targets, self.sites = set(), set()
        self.retained = 0

    def unmatched(self, kind, old, new):
        # Never match across two visits. Keep the entire historical interval
        # if ownership changed. For a retained root with changed children,
        # identify an ordered edit within that single frame for inspection.
        root = old if kind == "ORPHAN_ROOT" else old.root
        if not root:
            return
        spans = [(0, len(root.raw))]
        if kind == "TREE_CHANGED" and root.row == new.root.row:
            edits = SequenceMatcher(None, root.raw, new.root.raw, autojunk=False)
            spans = [(a, b) for op, a, b, _, _ in edits.get_opcodes() if op in ("replace", "delete")]
        for first, last in spans:
            for i in range(first, last):
                self.omitted.write(str(root.first + i).encode("ascii") + b"\t" + root.raw[i])
            self.lost += last - first

    def record(self, kind, old=None, new=None, difference=None):
        before = old.describe() if old else {}
        after = new.describe() if new else {}
        self.counts[kind] += 1
        self.groups[(kind, *group_key(before), *group_key(after))] += 1
        if kind == "NEW_ROOT":
            root = new.root
            self.targets.add(root.row[5:7])
            self.sites.add(new.visit)
            self.candidates.update(rows=len(root.raw), direct=1, nested=root.nested, services=root.services)
            self.candidates["root_" + root.outcome] += 1
        data = dict(kind=kind, before=before, after=after)
        if difference:
            data["difference"] = difference
        if old:
            self.unmatched(kind, old, new)
        self.stream.write(json.dumps(data, separators=(",", ":"), ensure_ascii=False) + "\n")

    def consume(self, left, right):
        a = left.paired(lambda item: self.record("ORPHAN_ROOT", old=item))
        b = right.paired(lambda item: self.record("ORPHAN_ROOT", new=item))
        with closing(a), closing(b):
            for old, new in aligned(a, b):
                kind = classify(old, new)
                if not kind:
                    if old.root:
                        self.retained += len(old.root.raw)
                    continue
                difference = first_difference(old.root, new.root) if kind == "TREE_CHANGED" else None
                self.record(kind, old, new, difference)

    def summary(self, out, left, right, rules, error):
        columns = ("code", "id", "image", "method", "name")
        with (out / "groups.csv").open("x", encoding="utf8", newline="") as f:
            writer = csv.writer(f, lineterminator="\n")
            writer.writerow(("kind", *(s + k for s in ("old_", "new_") for k in columns), "count"))
            for key, count in sorted(self.groups.items()):
                writer.writerow((*key, count))
        status = "ADDITIVE" if self.counts else "UNCHANGED"
        if self.counts.keys() - {"NEW_ROOT"}:
            status = "REVIEW"
        data = dict(status=status, changes=self.counts, retained_managed_rows=self.retained,
                    unmatched_before_rows=self.lost,
                    candidates=dict(self.candidates, distinct_targets=len(self.targets),
                                    entry_qualified_sites=len(self.sites)),
                    bindings={k: len(v) for k, v in rules.items()},
                    before=dict(left.stats, sha256=left.hashes), after=dict(right.stats, sha256=right.hashes),
                    application=APP, occurrence="entry and physical visit ordinal, input value unavailable",
                    scope="structural comparison only, no PE body verification or declaration credit")
        if error:
            data.update(status="INVALID", error=error, partial=True)
        else:
            data["unretained_before_rows"] = left.stats["managed_rows"] - self.retained
        (out / "summary.json").write_text(json.dumps(data, indent=2, sort_keys=True) + "\n",
                                          encoding="utf8", newline="\n")
        return data


def compare(before, after, out, *, rules=None):
    check(not out.exists(), "refuse to replace an existing output directory")
    for p in (before, after):
        check(all((p / name).is_file() for name in ("audit.tsv", "managed.tsv")), f"missing capture in {p}")
    rules = rules or {}
    left, right = (Capture(folder, rules) for folder in (before, after))
    out.mkdir(parents=True)
    error = None
    with (out / "changes.jsonl").open("x", encoding="utf8", newline="\n") as stream, \
            (out / "omitted.tsv").open("xb") as omitted:
        report = Report(stream, omitted)
        try:
            report.consume(left, right)
            check(left.stats["visits"] and right.stats["visits"], "empty audit stream")
            if not report.counts.keys() - {"NEW_ROOT"}:
                check(report.retained == left.stats["managed_rows"] and
                      report.retained + report.candidates["rows"] == right.stats["managed_rows"],
                      "unaccounted managed rows")
        except (ValueError, OSError) as failure:
            error = str(failure)
    return report.summary(out, left, right, rules, error)


def ny5_policy(folder):
    from priority_execution_paths import PROOF
    from priority_virtual_calls import policy
    from joint_report import records, uncompressed_digest
    path = folder / "virtual.csv"
    check(uncompressed_digest(path) == PROOF["virtual.csv"], "wrong NY5 virtual binding table")
    return policy({row["target"]: row["name"] for row in records(path)})


def main():
    parser = ArgumentParser(description=__doc__)
    for name in ("before", "after", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--ny5-archive", type=Path)
    args = parser.parse_args()
    rules = ny5_policy(args.ny5_archive) if args.ny5_archive else None
    result = compare(args.before, args.after, args.out, rules=rules)
    print(result["status"], result["changes"], args.out)
    if result["status"] in ("REVIEW", "INVALID"):
        raise SystemExit(result.get("error", "review changes.jsonl before any acceptance"))


if __name__ == "__main__":
    try:
        main()
    except (ImportError, OSError, ValueError) as failure:
        raise SystemExit(str(failure))
