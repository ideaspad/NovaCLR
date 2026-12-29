"""Replay Priority batch 36 for Span<T>.get_Item on four closed types.

From the checkout root with Python 3.11+:
python -B tests/compat/bcl_audit/priority_writable_span.py --input PRIOR --index BATCH35/declarations.csv
    --before CAPTURE35 --after CAPTURE36 --out NEW
python -B tests/compat/bcl_audit/priority_writable_span.py --verify COMPACT

PRIOR supplies the pinned caller, cases and trace. Each complete capture
contains plain/audit logs and errors plus audit.tsv and managed.tsv. The
compact check covers the small tables, manifest and declarations.csv if
present. It does not replace replay. Mismatches exit nonzero.
"""
import argparse
from collections import Counter, defaultdict
import csv
from dataclasses import dataclass
from itertools import zip_longest
from pathlib import Path
import tempfile

from priority_extrema import check_capture, preserved
from priority_product import digest, ledger, parse_events, prior_root, require, rows, signed
from priority_readonly import ARCHIVE_SHA, wire
from priority_span_getters import HANDLERS
from priority_widths import ARCHIVE, priority
from span_writable_cases import NATIVE, RW, WRITABLE, writable_events


INDEX = "796fbf4d17f3e884a41f47b92b368dd33e56899384f7664bfe3f0f923adf3906"
BEFORE = (
    "ccc2b1e5e00a054a04d1951690cf5c9f6f27f076330b1aec6f05bb6f70c75afa",
    "d38f9f692b489c38209030158d5e8bda7eedc92028160bd41090456b93ae38a0",
)
AFTER = (
    "6843f1f560d36927d5f0d78e82c7d4b5c6f119a267271b89d377f86dd7397dcf",
    "ffceedaea22e4406b5be57abc1871921217418fc6a341863b7b8a6d7c1240365",
)
OUTPUTS = {
    "by-task.csv": "eaa194394f76e2478b01db297d0cb07b18a92685ff9c53dac2d35b0d487e2db8",
    "changes.csv": "254f2579da9f1bc065be9773637dace62a6826f4a520fcb2142f0619cfd39446",
    "declarations.csv": "f30090368aae44373083bb3b277b6edcc93f18106308288401a7930bee7898b3",
    "sites.csv": "5adda8b02364edc73ddb86afe7a9ec39a9acffc8f60f6da0b7f0c28064c7255e",
}
SIGNATURE = "cc=28 arity=0 required=1 (Int32)->!0&"
# The previous ledger contained only Binary/000D0000. The closed owner,
# raw MemberRef, caller offset and exact handler all matter here.
# Values are raw MemberRef, entry-qualified sites, physical sites, visits.
CLOSED = {
    "Byte": ("0A0005EA", 122, 119, 2102),
    "Char": ("0A0005FD", 64, 63, 1495),
    "Int32": ("0A000664", 107, 107, 8865),
    "Single": ("0A00524C", 39, 39, 245),
}
# All five inputs reach the out-of-range index in each of these callers.
# SpanBytes32Cases.Change is shared by LocalElement and ManagedElement.
# The two caller entries remain distinct in sites.csv.
FAILURES = {
    ("060002F6", "IL_0022"): 5, ("060002F6", "IL_0036"): 5,  # ByteSpan19.Bounds
    ("0600174B", "IL_004E"): 10,  # SpanBytes32.Change
    ("0600175B", "IL_005B"): 5,  # SpanEnumerators.ReferenceConstructor
    ("06001824", "IL_0027"): 5,  # StackBytes32.Bounds
    ("06001D00", "IL_00B2"): 5,  # VectorMore32.SingleSpanCells
}


def declaration():
    return dict(signed.DECLARATION, task="TASK-031", type=RW, kind="property", name="Item",
                signature=SIGNATURE, tokens=WRITABLE, handler_ids="Binary/000D0000")


@dataclass(frozen=True)
class Call:
    site: tuple
    element: str

    @property
    def physical(self):
        return self.site[5], self.site[1]

    @property
    def fault(self):
        return self.physical in FAILURES

    @property
    def handler(self):
        opcode, operand = NATIVE[self.element]
        return ("SpanItem" if opcode == "10006" else HANDLERS[opcode]) + "/" + operand

    def dispatch(self, before):
        caller, il, _, _, entry, method = self.site
        if before:
            return wire((caller, il, *NATIVE[self.element], entry, method))
        return wire((RW + "::get_Item", il, "20001" if self.fault else "20000", WRITABLE, entry, method))

    def events(self):
        _, il, _, raw, entry, method = self.site
        return writable_events(entry, signed.IMAGE, method, il, raw, self.fault)


def inventory():
    path = ARCHIVE / "priority-sites.csv"
    require(digest(path) == ARCHIVE_SHA, "Priority caller archive changed")
    bindings, refs = {}, set()
    signature = SIGNATURE.replace("cc=28", "cc=20")
    for element, (raw, *_) in CLOSED.items():
        closed = f"valuetype [System.Runtime]{RW}<{element}>"
        identity = priority.binding(declaration()["assembly_identity"], RW, "get_Item", signature, closed)
        require(identity not in bindings and raw not in refs, "duplicate writable Item closure")
        bindings[identity] = element, raw
        refs.add(raw)
    calls = {}
    for row in rows(path):
        if row["binding"] not in bindings:
            require(row["token"] not in refs, "wrong binding for writable Item MemberRef")
            continue
        site = tuple(row[key] for key in priority.TRACE)
        element, raw = bindings[row["binding"]]
        key = wire(site)
        require(key not in calls and site[2:4] == ("28", raw), "wrong or duplicate writable Item site")
        calls[key] = Call(site, element)
    require(len(calls) == 332 and len({c.physical for c in calls.values()}) == 328 and
            len({c.site[4] for c in calls.values()}) == 133, "wrong writable Item inventory")
    return calls


def check_counts(visits):
    sites, totals, faults = Counter(), Counter(), Counter()
    physical = defaultdict(set)
    for call, count in visits.items():
        require(count > 0 and call.site[3] == CLOSED[call.element][0], "unvisited or mismatched writable Item")
        sites[call.element] += 1
        physical[call.element].add(call.physical)
        totals[call.element] += count
        if call.fault:
            require(count == 5, "wrong writable Item failures in this entry")
            faults[call.physical] += count
    for element, (_, entries, positions, calls) in CLOSED.items():
        require((sites[element], len(physical[element]), totals[element]) == (entries, positions, calls),
                f"wrong writable Item counts for {element}")
    require(visits.total() == 12707 and faults == FAILURES, "wrong writable Item visits or unwinding")


def compare(left, right, prior, current, calls):
    current = iter(current)
    history = parse_events(csv.reader(preserved(prior, current), delimiter="\t"))
    visits, events = Counter(), Counter()
    pending = None
    for line, (old, new) in enumerate(zip_longest(left, right), 1):
        require(old and new, f"dispatch length changed at {line}")
        if pending:
            call, pending = pending, None
            require(old == call.dispatch(True) and new == call.dispatch(False), f"wrong writable Item dispatch at {line}")
            for event in call.events():
                require(next(current, None) == wire(event), f"wrong writable Item subtree at {line}")
                events[event[-1]] += 1
            visits[call] += 1
            continue
        require(old == new, f"unrelated or caller dispatch changed at {line}")
        pending = calls.get(old)
        if b"\t2000" in old and old.split(b"\t")[2] in (b"20000", b"20001"):
            for _ in prior_root(history, signed.IMAGE):
                pass
    require(not pending and set(visits) == set(calls.values()), "missing writable Item dispatch")
    require(next(history, None) is None and next(current, None) is None, "extra managed event")
    require(events == {"enter": 12742, "return": 12672, "unwind": 70, "throw": 35, "service": 12707},
            "unexpected writable Item event totals")
    check_counts(visits)
    return visits


def classify(table, visits):
    check_counts(visits)
    tasks, changes = defaultdict(Counter), []
    for row in table:
        row["before"] = row["after"]
        relevant = row["type"] == RW and row["name"] == "Item"
        if row["module"] == "System.Private.CoreLib" and (relevant or WRITABLE in row["tokens"].split()):
            require(not changes and row == declaration(), "wrong previous writable Item declaration")
            handlers = sorted({c.handler for c in visits})
            prior = row["handler_ids"]
            row.update(after="ORIGINAL", handler_ids="")
            direct = visits.total()
            unwinds = sum(n for c, n in visits.items() if c.fault)
            returns = direct - unwinds
            changes.append(dict(row, prior_handler=prior, observed_handlers=" ".join(handlers),
                                closures=len(CLOSED), entry_sites=len(visits),
                                physical_sites=len({c.physical for c in visits}),
                                direct=direct, returns=returns, unwinds=unwinds, unsafe_add=returns,
                                throw_helper=unwinds, exception_service=unwinds, throws=unwinds,
                                events=3 * returns + 6 * unwinds))
        tasks[row["task"]][row["after"]] += 1
    require(len(changes) == 1, "missing writable Item declaration")
    tasks["TOTAL"] = sum(tasks.values(), Counter())
    return changes, tasks


def replay(inputs, before, after):
    for name, expected in signed.INPUTS.items():
        require(digest(inputs / name) == expected, f"wrong Priority input {name}")
    check_capture(before, BEFORE)
    check_capture(after, AFTER)
    with (before / "audit.tsv").open("rb") as left, (after / "audit.tsv").open("rb") as right, \
            (before / "managed.tsv").open("rb") as prior, (after / "managed.tsv").open("rb") as current:
        return compare(left, right, prior, current, inventory())


def project(index, visits, out):
    require(digest(index) == INDEX, "wrong batch-35 declarations")
    table = list(rows(index))
    changes, tasks = classify(table, visits)
    fields = ["NATIVE", "ORIGINAL", "NATIVE+ORIGINAL", "UNKNOWN"]
    ledger.write(out / "changes.csv", list(changes[0]), changes)
    ledger.write(out / "declarations.csv", list(table[0]), table)
    ledger.write(out / "by-task.csv", ["task", "declared", *fields],
                 ({"task": task, "declared": counts.total(), **{k: counts[k] for k in fields}}
                  for task, counts in sorted(tasks.items())))
    sites = [dict(definition=WRITABLE, element=c.element, **dict(zip(priority.TRACE, c.site)),
                  prior_handler=c.handler, calls=n, returns=0 if c.fault else n, unwinds=n if c.fault else 0)
             for c, n in sorted(visits.items(), key=lambda pair: pair[0].site)]
    ledger.write(out / "sites.csv", list(sites[0]), sites)
    with (out / "outputs.sha256").open("x", encoding="ascii", newline="\n") as manifest:
        for file in sorted(out.glob("*.csv")):
            print(digest(file), file.name, sep="  ", file=manifest)


def verify(folder):
    manifest = "".join(f"{sha}  {name}\n" for name, sha in OUTPUTS.items()).encode("ascii")
    require(len(OUTPUTS) == 4 and (folder / "outputs.sha256").read_bytes() == manifest, "wrong manifest")
    for name, sha in OUTPUTS.items():
        file = folder / name
        if name != "declarations.csv" or file.exists():
            require(digest(file) == sha, f"wrong digest for {name}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    keys = ("input", "index", "before", "after", "out")
    for key in (*keys, "verify"):
        parser.add_argument("--" + key, type=Path)
    args = parser.parse_args()
    values = [getattr(args, key) for key in keys]
    if args.verify:
        if any(values):
            parser.error("select compact verification or complete replay")
        verify(args.verify)
        print("PASS batch 36 compact tables")
        return
    if not all(values):
        parser.error("generation requires --input --index --before --after --out")
    require(not args.out.exists() and digest(args.index) == INDEX, "existing output or wrong batch-35 ledger")
    visits = replay(args.input, args.before, args.after)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        folder = Path(tmp) / "ledger"
        folder.mkdir()
        project(args.index, visits, folder)
        verify(folder)
        folder.rename(args.out)
    print("PASS batch 36, 12707 direct calls, 12672 returns, 35 managed throws, 38226 new events")


if __name__ == "__main__":
    main()
