"""Verify the adjacent INumber<int>.MaxNative/MinNative change by replaying both raw streams.

Use --sample only for the five-entry subcapture. The full captures use plain/audit logs.
The output is an observation table. The caller supplies a previous declarations.csv.
"""
import argparse
from collections import Counter
import csv
from itertools import zip_longest
from pathlib import Path

from constrained_order_priority import CLIENT, CASES, digest
from decimal_cases import CORE
from migration import require
from native_order_records import COMPARISONS, FACE, IMPL, NUMBER, NativeSite
from number_order_records import DEFAULTS, line
from priority_number_order import ROOT, CALLER, TOKEN, RANGE, original_returns

BINDINGS = (
    NativeSite(CALLER, TOKEN, "IL_0059", "0A00388C", "MaxNative"),
    NativeSite(CALLER, TOKEN, "IL_0066", "0A00388D", "MinNative"),
)
SAMPLE = {"NamedMath32Cases::GenericConstants", "NamedMath32Cases::GenericEstimates",
          "NamedMath32Cases::GenericScale", "NumericWide32Cases::GenericPositive", ROOT}


def controls():
    for name, token, owner, pos, member, code, visits in (
        ("Special", "06001229", "GenericConstants", "00AE", "0A003469", "0F", 5),
        ("Special", "06001229", "GenericConstants", "00C7", "0A003482", "0D", 5),
        ("Estimate", "06001224", "GenericEstimates", "0049", "0A003469", "0F", 10),
        ("Estimate", "06001224", "GenericEstimates", "0091", "0A003469", "0F", 10),
    ):
        caller, entry = ("NamedMath32Cases::" + key for key in (name, owner))
        for tag in ("0C", "0D"):
            service = line(caller, "IL_" + pos, "10119", tag + "0000" + code, entry, token)
            call = line(caller, f"IL_{int(pos, 16) + 6:04X}", "28", member, entry, token)
            yield service, (call, visits)


def compare_dispatch(before, after):
    changes = {s.service(ROOT): s for s in BINDINGS}
    expected = dict(controls())
    expected.update({k: (v.call(ROOT), 5) for k, v in changes.items()})
    codes = {row.split(b"\t")[3] for row in expected}
    # A newly observed floating MaxNative/MinNative would change classification.
    codes.update(tag + suffix for tag in (b"0C", b"0D") for suffix in (b"000048", b"00004B"))
    observed = Counter()
    previous = None
    total = 0
    for total, (old, new) in enumerate(zip_longest(before, after), 1):
        require(old and new, f"truncated dispatch {total}")
        if old in expected:
            require(previous == expected[old][0], f"wrong physical caller {total}")
            observed[old] += 1
        elif b"\t10119\t" in old and old.split(b"\t")[3] in codes:
            raise ValueError(f"unregistered order service {total}")
        elif b"\t20000\t06003272\t" in old or b"\t20000\t06003275\t" in old:
            raise ValueError(f"prior default entry {total}")
        wanted = changes[old].result(ROOT) if old in changes else old
        require(new == wanted, f"wrong dispatch {total}")
        previous = old
    require(observed == {k: v[1] for k, v in expected.items()}, "wrong prior service counts")
    return total


def compare_managed(before, after):
    # Anchor each insertion between the old Min/Max frames and the old explicit Number implementations.
    start = tuple(original_returns())
    prior = start + tuple(row for item in RANGE for row in item.returns(ROOT, CLIENT))
    inserted = tuple(row for item in BINDINGS for row in item.events(ROOT, CLIENT))
    prefix = ROOT.encode() + b"\t"
    relevant = {x.encode() for x in DEFAULTS.values()}
    old = kept = extra = 0
    for kept, row in enumerate(before, 1):
        require(next(after, None) == row, f"moved prior event {kept}")
        if not row.startswith(prefix):
            if b"\t06003272\t" in row or b"\t06003275\t" in row:
                cols = row.rstrip(b"\n").split(b"\t")
                require(cols[5] != CORE.encode() or cols[6] not in relevant, "unrecorded prior default")
            continue
        require(row == prior[old % len(prior)], f"wrong prior subtree {kept}")
        old += 1
        if old % len(prior) == len(start):
            for item in inserted:
                require(next(after, None) == item, f"invalid original edge {kept}/{extra}")
                extra += 1
    require(next(after, None) is None and old == 50 and extra == 40, "wrong managed event counts")
    return kept, extra


def compare(before, after, sample=False):
    reference = None
    roles = ("priority_plain", "bcl_audit_host") if sample else ("plain", "audit")
    counts = b"5 rows=25" if sample else b"7114 rows=35570"
    for folder in before, after:
        for role in roles:
            result = (folder / (role + ".log")).read_bytes()
            require(not (folder / (role + ".err")).stat().st_size and result and
                    result.splitlines()[-1] == b"NovaCLR priority methods=" + counts + b" exceptions=0",
                    "incomplete host results")
            require(reference is None or reference == result, "different results")
            reference = result
    with (before / "audit.tsv").open("rb") as old, (after / "audit.tsv").open("rb") as new:
        count = compare_dispatch(old, new)
    with (before / "managed.tsv").open("rb") as old, (after / "managed.tsv").open("rb") as new:
        kept, added = compare_managed(old, new)
    require(count == (2682 if sample else 2912342), "wrong dispatch dimensions")
    if sample:
        from native_order_rejections import check
        require(kept == 398 and digest(before / "audit.tsv") ==
                "a2bb6de841e2243ed21ead2ef9f6e07464304c46264992f2724643638cef6c64" and
                digest(before / "managed.tsv") ==
                "7904a528984d46945979c8b292cf825cca47436256c5c5c9c2b0e3a4da50365d", "wrong prior sample")
        check(before, after, compare_dispatch, compare_managed, BINDINGS)
    print("PASS", "sample" if sample else "Priority", "dispatches", count, "changed 10 controls 60",
          "events retained", kept, "added", added)
    for folder in before, after:
        print(folder.name, digest(folder / "audit.tsv"), digest(folder / "managed.tsv"))


def declarations(ledger, out):
    # Private MethodImpl bodies can share an RID with public declarations in other modules.
    public, private = {}, {}
    for operation, token in DEFAULTS.items():
        service, _, slot, predicate, target = COMPARISONS[operation]
        public[token] = (NUMBER, operation, "IL", "(!0,!0)->!0", "GenericNumber/" + service, "ORIGINAL", 5, 0)
        code = "0D" if predicate == "op_GreaterThan" else "0F"
        handlers = " ".join("GenericNumber/" + tag + "0000" + code for tag in ("0C", "0D"))
        public[slot] = (FACE, predicate, "Abstract", "(!0,!1)->!2", handlers, "NATIVE", 0,
                        10 if predicate == "op_GreaterThan" else 50)
        private[target] = ("System.Int32", IMPL + predicate, "IL", "", "", "PRIVATE", 5, 0)
    found = set()
    identity = "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a"
    with ledger.open(encoding="utf-8-sig", newline="") as stream:
        count = 0
        for count, row in enumerate(csv.DictReader(stream), 1):
            if row["module"] != "System.Private.CoreLib":
                continue
            for token in row["tokens"].split():
                require(token not in private, "comparison body cannot be a separate public entry")
                if token not in public:
                    continue
                owner, name, kind, signature, handlers, *_ = public[token]
                require(token not in found and row["task"] == "TASK-034" and row["scope"] == "public" and
                        row["assembly_identity"] == identity and row["type"] == owner and row["name"] == name and
                        row["signature"] == "cc=00 arity=0 required=2 " + signature and row["indexed"] == "1" and
                        row["kind"] == "method" and row["tokens"] == token and row["static"] == kind and
                        row["after"] == "NATIVE" and row["handler_ids"] == handlers, "wrong prior row " + token)
                found.add(token)
    require(count == 54602 and found == set(public), "wrong declaration scope")
    with out.open("x", encoding="utf8", newline="") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(("implementation_sha256", "method_def", "owner", "name", "prior_public_route",
                         "observed_public_route", "old_handlers", "retained_handlers", "original_returns",
                         "retained_native_calls"))
        for token, (owner, name, _, _, handlers, after, returns, services) in sorted((public | private).items()):
            writer.writerow((CORE, token, owner, name, "NATIVE" if token in public else "",
                             after if token in public else "", handlers, handlers if services else "", returns, services))
    print("PASS 54602 declarations, 2 default implementations observed, 2 abstract controls, 2 private implementations")
    print("previous", digest(ledger), "observations", digest(out))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("before", "after", "priority", "ledger", "out"):
        parser.add_argument("--" + field, required=True, type=Path)
    parser.add_argument("--sample", action="store_true")
    args = parser.parse_args()
    require(digest(args.priority / "Priority.dll") == CLIENT and digest(args.priority / "cases.tsv") == CASES,
            "unexpected Priority input")
    compare(args.before, args.after, args.sample)
    declarations(args.ledger, args.out)
