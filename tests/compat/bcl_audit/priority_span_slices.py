"""Replay both Slice overloads on both Span owners in Priority batch 35.

From the checkout root with Python 3.11+:
python -B tests/compat/bcl_audit/priority_span_slices.py --input PRIOR --index BATCH34/declarations.csv
    --before CAPTURE34 --after CAPTURE35 --out NEW
python -B tests/compat/bcl_audit/priority_span_slices.py --verify COMPACT

PRIOR supplies the frozen caller, cases and trace. A capture contains audit
and plain logs and errors plus audit.tsv and managed.tsv. Compact verification
covers the small tables and manifest, plus declarations.csv when present.
All mismatches exit nonzero. Both raw streams are required for a replay.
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
from priority_span_getters import HANDLERS, INT_TASK, RANGE, TASK
from priority_widths import ARCHIVE, priority
from span_slice_cases import CTOR, TARGETS, slice_events


INDEX = "8bb27fbb32df8501b2e41eb420ea474f4f229b58519a131d0a2bfc8dc4185a9c"
BEFORE = ("b128f9e05b2cb84b2ad80a10f172f59dcf63a316ec7bea1008483066b59402e0",
          "4256f3f3cd821b0717ce3223c22ff9a09ca09ef6c0233248a3fa8209d9e18760")
AFTER = ("ccc2b1e5e00a054a04d1951690cf5c9f6f27f076330b1aec6f05bb6f70c75afa",
         "d38f9f692b489c38209030158d5e8bda7eedc92028160bd41090456b93ae38a0")
OUTPUTS = {
    "by-task.csv": "38bfcabdccc1508491de878f20d802adaf4e2c0287c22eaf346a48c19065aa0c",
    "changes.csv": "61f5a68e82c7135442d5a89a333273f67990805a777b08858c89cef3d6fe00f3",
    "declarations.csv": "796fbf4d17f3e884a41f47b92b368dd33e56899384f7664bfe3f0f923adf3906",
    "sites.csv": "eaf3932c05e45ce3a98785d774e3719680766f8c80fffea08ba746f7bc4a1e1d",
}

# The old ledger recorded only the Byte handlers. The MemberRef and closed
# receiver, not the shared operation, distinguish overloads in each image.
NATIVE = {
    "Byte": ("10087", "00040000"), "Char": ("10094", "00000006"),
    "Int32": ("10016", "00000000"), "Single": ("10114", "00000005"),
    "String": ("100AC", "00000006"), "Object": ("100AC", "00000006"),
    TASK: ("100DB", "00000005"), INT_TASK: ("100DB", "00000005"),
    RANGE: ("100AB", "0000000A"),
}
# Element, raw MemberRef, physical caller sites, dynamic invocations.
CLOSED = {
    "06001CE9": (
        ("Byte", "0A000621", 47, 235), ("Char", "0A00099D", 1, 5),
        ("Int32", "0A0042BD", 7, 35), ("Object", "0A003C77", 3, 15),
        ("Single", "0A005252", 18, 90), ("String", "0A003C6A", 2, 10),
        (TASK, "0A0046D4", 1, 5), (INT_TASK, "0A0047E4", 1, 5),
    ),
    "06001CEA": (
        ("Byte", "0A00061D", 27, 135), ("Char", "0A00099A", 7, 32),
        ("Int32", "0A0006D3", 17, 85), ("Object", "0A003C72", 2, 10),
        ("Single", "0A00524B", 1, 5), ("String", "0A003C6B", 1, 5),
        (INT_TASK, "0A002836", 3, 15),
    ),
    "06001E8B": (
        ("Byte", "0A000619", 60, 300), ("Char", "0A000997", 11, 48),
        ("Int32", "0A002C06", 15, 75), ("Single", "0A005248", 28, 140),
        (RANGE, "0A00434A", 1, 5),
    ),
    "06001E8C": (
        ("Byte", "0A00061A", 85, 495), ("Char", "0A000999", 18, 88),
        ("Int32", "0A0006D4", 9, 45), ("Single", "0A00525D", 5, 25),
        (RANGE, "0A004348", 1, 25),
    ),
}
# Independent source expectations for every input. BinaryCases.SliceFailure
# requests (-1 or 4, 3) on a short view. ReferenceSpanCases.Bounds uses (3, 1)
# and Int32.MaxValue. SpanRootCases.EmptyAndBounds slices an empty view at 1.
# StackBytes32Cases.Bounds passes -1. All other sites construct a subview.
FAILURES = {
    ("0600022B", "IL_0017"): "06001E8C",
    ("0600153B", "IL_0044"): "06001CEA",
    ("0600153B", "IL_005B"): "06001CE9",
    ("0600176A", "IL_0052"): "06001CE9",
    ("06001824", "IL_003D"): "06001E8B",
}


def declaration(token):
    owner, n = TARGETS[token]
    parameters = ",".join(["Int32"] * n)
    signature = f"cc=20 arity=0 required={n} ({parameters})->valuetype [System.Runtime]{owner}<!0>"
    return dict(signed.DECLARATION, task="TASK-031", type=owner, name="Slice", kind="method",
                signature=signature, tokens=token, handler_ids="Binary/00040000")


@dataclass(frozen=True)
class Call:
    site: tuple
    token: str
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
        return ("SpanSlice" if opcode == "10016" else HANDLERS[opcode]) + "/" + operand

    def dispatch(self, before):
        caller, il, _, _, entry, method = self.site
        if before:
            return wire((caller, il, *NATIVE[self.element], entry, method))
        target = TARGETS[self.token][0] + "::Slice"
        return wire((target, il, "20001" if self.fault else "20000", self.token, entry, method))

    def events(self):
        _, il, _, raw, entry, method = self.site
        return slice_events(entry, signed.IMAGE, method, il, raw, self.token, self.fault)


def inventory():
    path = ARCHIVE / "priority-sites.csv"
    require(digest(path) == ARCHIVE_SHA, "Priority caller archive changed")
    bindings, refs = {}, set()
    for token, closures in CLOSED.items():
        d = declaration(token)
        for element, raw, _, _ in closures:
            closed = f"valuetype [System.Runtime]{d['type']}<{element}>"
            identity = priority.binding(d["assembly_identity"], d["type"], d["name"], d["signature"], closed)
            require(identity not in bindings and raw not in refs, "duplicate Slice closure")
            bindings[identity] = token, element, raw
            refs.add(raw)
    calls = {}
    for row in rows(path):
        if row["binding"] not in bindings:
            require(row["token"] not in refs, "wrong binding for Slice MemberRef")
            continue
        site = tuple(row[key] for key in priority.TRACE)
        token, element, raw = bindings[row["binding"]]
        key = wire(site)
        require(key not in calls and site[2:4] == ("28", raw), "wrong or duplicate Slice site")
        calls[key] = Call(site, token, element)
    require(len(calls) == len({c.physical for c in calls.values()}) == 371 and len(refs) == 25,
            "wrong physical Slice inventory")
    return calls


def check_counts(visits):
    sites, totals, faults = Counter(), Counter(), Counter()
    for call, count in visits.items():
        require(count > 0, "unvisited Slice site")
        raw = call.site[3]
        sites[raw] += 1
        totals[raw] += count
        if call.fault:
            require(call.token == FAILURES[call.physical], "wrong Slice failure overload")
            faults[call.physical] += count
    for closures in CLOSED.values():
        for _, raw, site_count, calls in closures:
            require((sites[raw], totals[raw]) == (site_count, calls), f"wrong Slice counts for {raw}")
    require(visits.total() == 1933 and faults == {key: 5 for key in FAILURES},
            "wrong Slice visit or unwinding count")


def compare(left, right, prior, current, calls):
    current = iter(current)
    history = parse_events(csv.reader(preserved(prior, current), delimiter="\t"))
    visits, events = Counter(), Counter()
    pending = None
    for line, (old, new) in enumerate(zip_longest(left, right), 1):
        require(old and new, f"dispatch length changed at {line}")
        if pending:
            call, pending = pending, None
            require(old == call.dispatch(True) and new == call.dispatch(False), f"wrong Slice dispatch at {line}")
            for event in call.events():
                require(next(current, None) == wire(event), f"wrong Slice subtree at {line}")
                events[event[-1]] += 1
            visits[call] += 1
            continue
        require(old == new, f"unrelated or caller dispatch changed at {line}")
        pending = calls.get(old)
        if b"\t2000" in old and old.split(b"\t")[2] in (b"20000", b"20001"):
            for _ in prior_root(history, signed.IMAGE):
                pass
    require(not pending and set(visits) == set(calls.values()), "missing Slice dispatch")
    require(next(history, None) is None and next(current, None) is None, "extra managed event")
    require(events == {"enter": 3866, "return": 3816, "unwind": 50, "throw": 25, "service": 1933},
            "unexpected Slice event totals")
    check_counts(visits)
    return visits


def classify(table, visits):
    check_counts(visits)
    tasks, changes, seen = defaultdict(Counter), [], set()
    for row in table:
        row["before"] = row["after"]
        token = row["tokens"]
        relevant = row["type"] in {owner for owner, _ in TARGETS.values()} and row["name"] == "Slice"
        if row["module"] == "System.Private.CoreLib" and (relevant or set(token.split()) & CLOSED.keys()):
            require(token in CLOSED and token not in seen and row == declaration(token),
                    f"wrong previous declaration {token}")
            seen.add(token)
            group = {c: n for c, n in visits.items() if c.token == token}
            direct = sum(group.values())
            unwinds = sum(n for c, n in group.items() if c.fault)
            returns = direct - unwinds
            handlers = sorted({c.handler for c in group})
            prior = row["handler_ids"]
            row.update(after="ORIGINAL", handler_ids="")
            changes.append(dict(row, prior_handler=prior, observed_handlers=" ".join(handlers),
                                closures=len(CLOSED[token]), physical_sites=len(group),
                                direct=direct, returns=returns, unwinds=unwinds,
                                ctor=CTOR[row["type"]][1], ctor_entries=returns, unsafe_add=returns,
                                throw_helper=unwinds, exception_service=unwinds, throws=unwinds,
                                events=5 * returns + 6 * unwinds))
        tasks[row["task"]][row["after"]] += 1
    require(seen == CLOSED.keys(), "missing Slice declaration")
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
    require(digest(index) == INDEX, "wrong batch-34 declarations")
    table = list(rows(index))
    changes, tasks = classify(table, visits)
    fields = ["NATIVE", "ORIGINAL", "NATIVE+ORIGINAL", "UNKNOWN"]
    ledger.write(out / "changes.csv", list(changes[0]), changes)
    ledger.write(out / "declarations.csv", list(table[0]), table)
    ledger.write(out / "by-task.csv", ["task", "declared", *fields],
                 ({"task": task, "declared": counts.total(), **{k: counts[k] for k in fields}}
                  for task, counts in sorted(tasks.items())))
    sites = [dict(definition=c.token, element=c.element, **dict(zip(priority.TRACE, c.site)),
                  prior_handler=c.handler, calls=n, returns=0 if c.fault else n, unwinds=n if c.fault else 0)
             for c, n in sorted(visits.items(), key=lambda pair: (pair[0].token, pair[0].site))]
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
        print("PASS batch 35 compact tables")
        return
    if not all(values):
        parser.error("generation requires --input --index --before --after --out")
    require(not args.out.exists() and digest(args.index) == INDEX, "existing output or wrong batch-34 ledger")
    visits = replay(args.input, args.before, args.after)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        folder = Path(tmp) / "ledger"
        folder.mkdir()
        project(args.index, visits, folder)
        verify(folder)
        folder.rename(args.out)
    print("PASS batch 35, 1933 direct calls, 1908 Slice constructors, 25 managed throws, 9690 new events")


if __name__ == "__main__":
    main()
