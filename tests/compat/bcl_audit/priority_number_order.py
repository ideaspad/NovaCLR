"""Compare complete adjacent Priority captures or a three-entry subset.

--before and --after are dual-host captures using the identical, original cases.tsv,
Priority.dll and Microsoft.VisualBasic.Core, System.Runtime, System.Private.CoreLib
(in that order). --sample restricts inputs to the exact checked three-entry sample.
--ledger is the previous declarations.csv. The only output is an observation table.
"""
import argparse
from collections import Counter
import csv
from itertools import zip_longest
from pathlib import Path

from constrained_order_priority import CLIENT, CASES, digest
from decimal_cases import CORE
from migration import require
from number_order_records import Binding, DEFAULTS, TARGETS, line


ROOT = "NumericWide32Cases::GenericRange"
CALLER = "NumericWide32Cases::Range"
TOKEN = "060013C1"
RANGE = (
    Binding(CALLER, TOKEN, "IL_008F", "0A0034A2", "MaxNumber"),
    Binding(CALLER, TOKEN, "IL_009C", "0A0034A1", "MinNumber"),
)
EXISTING = (
    Binding(CALLER, TOKEN, "IL_0024", "0A00349F", "Min"),
    Binding(CALLER, TOKEN, "IL_0047", "0A00388B", "Max"),
)


def fixed_controls():
    for tag in ("0C", "0D"):
        for site in RANGE:
            at = "IL_007C" if site.operation == "MaxNumber" else "IL_0065"
            call = Binding("NamedMath32Cases::Scale", "06001235", at, site.member, site.operation)
            entry = "NamedMath32Cases::GenericScale"
            yield call.service(entry, tag), call.call(entry)
    for at, prefix, member, op in (("IL_005F", "IL_0059", "0A00388C", "48"),
                                    ("IL_006C", "IL_0066", "0A00388D", "4B")):
        yield line(CALLER, prefix, "10119", "000000" + op, ROOT, TOKEN), line(CALLER, at, "28", member, ROOT, TOKEN)


def compare_dispatch(before, after):
    controls = dict(fixed_controls())
    changes = {site.service(ROOT): site for site in RANGE}
    expected = {**controls, **{key: s.call(ROOT) for key, s in changes.items()}}
    codes = {r.split(b"\t")[3] for r in expected}
    visits = Counter()
    previous = None
    total = 0
    for total, (old, current) in enumerate(zip_longest(before, after), 1):
        require(old and current, f"truncated dispatch {total}")
        if old in expected:
            require(previous == expected[old], f"wrong physical caller {total}")
            visits[old] += 1
        elif b"\t10119\t" in old and old.split(b"\t")[3] in codes:
            raise ValueError(f"unmapped relevant dispatch {total}")
        elif b"\t20000\t060016A8\t" in old or b"\t20000\t060016AA\t" in old:
            raise ValueError("expected a pre-migration capture")
        wanted = changes[old].result(ROOT) if old in changes else old
        require(current == wanted, f"wrong dispatch result {total}")
        previous = old
    require(visits == {record: 5 for record in expected}, "wrong fixed visits")
    return total


def original_returns():
    for site in EXISTING:
        op = site.operation
        _, _, impl, leaf, _ = TARGETS[op + "Number"]
        yield line(ROOT, CORE, impl, "IL_0002", leaf, CORE, leaf, "System.Math::" + op)
        yield line(ROOT, CLIENT, TOKEN, site.at, site.member, CORE, impl, "System.Int32::" + op)


def compare_managed(before, after):
    # Preserve existing Int32.Min/Max returns. Each new explicit implementation
    # invokes one of those same methods again, in a different parent activation.
    anchors = tuple(original_returns())
    required = tuple(row for site in RANGE for row in site.returns(ROOT, CLIENT))
    prefix = ROOT.encode() + b"\t"
    old_count = kept = extra = 0
    for kept, row in enumerate(before, 1):
        require(next(after, None) == row, f"missing or moved prior event {kept}")
        if not row.startswith(prefix):
            continue
        require(row == anchors[old_count % len(anchors)], f"unexpected previous subtree {kept}")
        old_count += 1
        if old_count % len(anchors) == 0:
            for added in required:
                require(next(after, None) == added, f"wrong inserted frame {kept}/{extra}")
                extra += 1
    require(next(after, None) is None and old_count == 20 and extra == 30, "wrong event counts")
    return kept, extra


def same_hosts(before, after, sample):
    roles = ("priority_plain", "bcl_audit_host") if sample else ("plain", "audit")
    suffix = b"3 rows=15" if sample else b"7114 rows=35570"
    reference = None
    for folder in (before, after):
        for role in roles:
            log = (folder / (role + ".log")).read_bytes()
            require(not (folder / (role + ".err")).stat().st_size and log and
                    log.splitlines()[-1] == b"NovaCLR priority methods=" + suffix + b" exceptions=0",
                    "incomplete host results")
            require(reference is None or reference == log, "different host results")
            reference = log


def compare(before, after, sample=False):
    same_hosts(before, after, sample)
    with (before / "audit.tsv").open("rb") as prior, (after / "audit.tsv").open("rb") as current:
        count = compare_dispatch(prior, current)
    with (before / "managed.tsv").open("rb") as prior, (after / "managed.tsv").open("rb") as current:
        kept, added = compare_managed(prior, current)
    require(count == (792 if sample else 2912342), "wrong dispatch dimensions")
    if sample:
        from number_order_rejections import check
        require(kept == 198 and digest(before / "audit.tsv") ==
                "cb60c368d2d9b172f3e24d20408b2d75b8b9b9a08d5019a946d00e1b9ca4e337" and
                digest(before / "managed.tsv") ==
                "fcd5c556b6b595abc3e3496d7d6792ea3f061a1ca1eb1d12cf3a57e70fee4a3c", "wrong old sample")
        check(before, after, compare_dispatch, compare_managed, RANGE)
    print("PASS", "sample" if sample else "Priority", "dispatches", count, "changed 10 controls 30",
          "managed retained", kept, "added", added)
    for folder in (before, after):
        print(folder.name, digest(folder / "audit.tsv"), digest(folder / "managed.tsv"))


def declarations(ledger, out):
    expected = {}
    interface = "System.Numerics.INumber`1"
    for site in RANGE:
        op = site.operation
        slot, root, inner, helper, service = TARGETS[op]
        expected[slot] = (interface, op, "NATIVE", " ".join("GenericNumber/" + tag + service[2:]
                                                           for tag in ("0C", "0D")), 0, 10)
        expected[root] = ("System.Int32", site.target.split("::")[1], "PRIVATE", "", 5, 0)
        expected[inner] = ("System.Int32", op[:3], "ORIGINAL", "", 5, 0)
        expected[helper] = ("System.Math", op[:3], "ORIGINAL", "", 5, 0)
    for op, slot in DEFAULTS.items():
        code = "48" if op == "MaxNative" else "4B"
        expected[slot] = (interface, op, "NATIVE", "GenericNumber/000000" + code, 0, 5)
    found = set()
    identity = "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a"
    with ledger.open(encoding="utf-8-sig", newline="") as stream:
        count = 0
        for count, row in enumerate(csv.DictReader(stream), 1):
            if row["module"] != "System.Private.CoreLib":
                continue
            for token in row["tokens"].split():
                if token not in expected:
                    continue
                owner, name, current, handlers, _, _ = expected[token]
                primitive = "!0" if owner == interface else "Int32"
                signature = f"cc=00 arity=0 required=2 ({primitive},{primitive})->{primitive}"
                require(token not in found and current != "PRIVATE" and row["task"] == "TASK-034" and
                        row["scope"] == "public" and row["assembly_identity"] == identity and
                        row["kind"] == "method" and row["tokens"] == token and row["static"] == "IL" and
                        row["signature"] == signature and row["type"] == owner and row["name"] == name and
                        row["after"] == current and row["handler_ids"] == handlers, "wrong declaration " + token)
                found.add(token)
    require(count == 54602 and found == {k for k, v in expected.items() if v[2] != "PRIVATE"},
            "unexpected declaration scope")
    with out.open("x", encoding="utf8", newline="") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(("implementation_sha256", "method_def", "owner", "name", "prior_public_route",
                         "retained_handlers", "added_original_returns", "retained_native_calls"))
        for token, (owner, name, old, handlers, added, controls) in sorted(expected.items()):
            writer.writerow((CORE, token, owner, name, "" if old == "PRIVATE" else old, handlers, added, controls))
    print("PASS 54602 declarations, 8 public controls, 2 private bodies, 0 classification changes")
    print("previous", digest(ledger), "observations", digest(out))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("before", "after", "priority", "ledger", "out"):
        parser.add_argument("--" + name, required=True, type=Path)
    parser.add_argument("--sample", action="store_true")
    args = parser.parse_args()
    require(digest(args.priority / "Priority.dll") == CLIENT and digest(args.priority / "cases.tsv") == CASES,
            "unexpected Priority input")
    compare(args.before, args.after, args.sample)
    declarations(args.ledger, args.out)
