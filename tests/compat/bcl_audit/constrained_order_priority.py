"""Compare the full unmodified Priority input before and after constrained order dispatch.

Run once with --hosts and --runtime to collect two fresh captures, or pass
--after to check a previously collected directory against --before. No ledger
files are edited. Both captures must use the same adjacent runtime revision.
"""
import argparse
from collections import Counter
import hashlib
from itertools import zip_longest
from pathlib import Path

from decimal_cases import CORE
from migration import require

CLIENT = "c024e216bd3dc56da2ff72e0b3be0b71fa6f367485f1f0c565cc342ab7153fc0"
CASES = "62dcd7023bce5af677fa2656d897c8df0d4ac5e100d90758207b2d043eafe69d"
# Exact call instructions and service PCs, not arbitrary occurrences of the same MemberRef.
SITES = (
    ("Positive", "060013C5", "IL_002B", "0A00388F", "0000004D", "Sign", "060016AB", "0600068C", 4),
    ("Range", "060013C1", "IL_0024", "0A00349F", "0000004A", "Min", "060016A9", "06000675", 5),
    ("Range", "060013C1", "IL_0047", "0A00388B", "00000047", "Max", "060016A7", "06000667", 5),
)


def digest(path):
    result = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            result.update(block)
    return result.hexdigest()


def line(*parts):
    return ("\t".join(parts) + "\n").encode("ascii")


def edges():
    for owner, caller, il, member, code, op, root, helper, count in SITES:
        name = "NumericWide32Cases::" + owner
        entry = "NumericWide32Cases::Generic" + owner
        child_il = "IL_0001" if op == "Sign" else "IL_0002"
        prefix = f"IL_{int(il[3:], 16) - 6:04X}"
        call = line(name, il, "28", member, entry, caller)
        old = line(name, prefix, "10119", code, entry, caller)
        new = line("System.Int32::" + op, il, "20000", root, entry, caller)
        child = line(entry, CORE, root, child_il, helper, CORE, helper, "System.Math::" + op)
        parent = line(entry, CLIENT, caller, il, member, CORE, root, "System.Int32::" + op)
        yield old, (call, new, child, parent, count)


def compare(before, after):
    for name in ("audit.log", "plain.log", "audit.err", "plain.err"):
        require((before / name).read_bytes() == (after / name).read_bytes(), name + " differs")
    plain = (after / "plain.log").read_bytes()
    require(plain == (after / "audit.log").read_bytes() and
            plain.splitlines()[-1] == b"NovaCLR priority methods=7114 rows=35570 exceptions=0" and
            not (after / "audit.err").stat().st_size and not (after / "plain.err").stat().st_size,
            "incomplete host results")
    targets = dict(edges())
    visits = Counter()
    extra = []
    previous = None
    audit_rows = 0
    with (before / "audit.tsv").open("rb") as src, (after / "audit.tsv").open("rb") as dst:
        for audit_rows, (prior, current) in enumerate(zip_longest(src, dst), 1):
            if prior in targets:
                call, new, child, parent, _ = targets[prior]
                require(previous == call and current == new, f"wrong replacement at dispatch row {audit_rows}")
                visits[prior] += 1
                extra.extend((child, parent))
            else:
                require(prior == current, f"unrelated dispatch change at row {audit_rows}")
            previous = prior
    require(visits == {site: item[-1] for site, item in targets.items()}, "wrong physical site visits")
    # The pre-migration generic wrappers have no other managed subtrees in this
    # capture. Check that fact before accepting the two-return insertions.
    entries = tuple({row.split(b"\t", 1)[0] + b"\t" for row in extra})
    kept = 0
    inserted = []
    with (before / "managed.tsv").open("rb") as src, (after / "managed.tsv").open("rb") as dst:
        for i, row in enumerate(dst, 1):
            if row.startswith(entries):
                inserted.append(row)
            else:
                require(next(src, None) == row, f"unrelated managed change at row {i}")
                kept += 1
        require(next(src, None) is None and inserted == extra, "incorrect managed insertions")
    print(f"PASS Priority dispatch={audit_rows} replaced={sum(visits.values())} "
          f"retained managed={kept} added={len(inserted)}")
    for capture in (before, after):
        for name in ("audit.tsv", "managed.tsv"):
            print(capture.name, name, digest(capture / name))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--before", type=Path, required=True)
    parser.add_argument("--after", type=Path, required=True)
    parser.add_argument("--priority", type=Path, required=True)
    parser.add_argument("--hosts", type=Path)
    parser.add_argument("--runtime", type=Path)
    args = parser.parse_args()
    require(digest(args.priority / "Priority.dll") == CLIENT and digest(args.priority / "cases.tsv") == CASES,
            "wrong Priority input")
    if args.hosts:
        require(args.runtime and not args.after.exists(), "expected --runtime and a new output directory")
        from test_priority_transitions import run_hosts
        run_hosts(args.priority.resolve(), args.hosts.resolve(), args.runtime.resolve(), args.after.resolve())
    compare(args.before, args.after)
