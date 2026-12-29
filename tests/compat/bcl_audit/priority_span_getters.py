"""Replay all closed Span and ReadOnlySpan getter sites in Priority batch 33.

Python 3.11+ at the checkout root, offline. A discrepancy exits nonzero.
python -B tests/compat/bcl_audit/priority_span_getters.py --input PRIOR --index BATCH32/declarations.csv
    --before CAPTURE32 --after CAPTURE33 --out NEW
python -B tests/compat/bcl_audit/priority_span_getters.py --verify COMPACT

PRIOR supplies Priority.dll, cases.tsv, trace.tsv. Both captures supply plain
and audit logs and errors, audit.tsv and managed.tsv. Compact mode verifies
only the archived small tables and their manifest, plus declarations.csv
if retained. The declaration denominator remains the frozen public surface.
"""
import argparse
from collections import Counter, defaultdict
import csv
from dataclasses import dataclass
from itertools import zip_longest
from pathlib import Path
import tempfile

from priority_extrema import check_capture, preserved
from priority_product import CORE_SHA, digest, ledger, parse_events, prior_root, require, rows, signed
from priority_readonly import ARCHIVE_SHA, RO, RW, wire
from priority_widths import ARCHIVE, priority


INDEX = "beaa95923a1a36ffa9b48662f873e222ea0cca6bdcc32976bb8418dfaab25332"
BEFORE = ("81e7cd99337327705753529633d50dbecc3a49b03ac55a683613fd0bde53ff84",
          "c0f4017828f7a1121b4a08c50e341ab1389f9596ed44369d57dd6ec16452a229")
AFTER = ("f1fa42c7bd97d42651cc68f1d4b426b94e33533354a5116a1c95a8d24161aea4",
         "493c083382b076ae1d6b563f2f8ef0760ee7a7e23e6cf7bcd406b28ce0ce9d25")
OUTPUTS = {
    "by-task.csv": "21fa4ff37614483b5eab0e4c49d1e45e4919d5e51ae2252ad9a3dd571aa29a25",
    "changes.csv": "57412b1b72b6a82788b8241d1f5f650454387d2bbd596fa09c2d8c382d0b4d40",
    "declarations.csv": "e0e6fbe494cd5bd5231cb133f22575013467a41add28aa854ca7a07d7c9153f5",
    "sites.csv": "1c96317aba4942661d21bea9c5601665ec91da3fca72fd13316034511c9ca0b2",
}

TASK = "class [System.Runtime]System.Threading.Tasks.Task"
INT_TASK = TASK + "\x601<Int32>"
GEN = "valuetype [System.Runtime]System.GCGenerationInfo"
PAUSE = "valuetype [System.Runtime]System.TimeSpan"
RANGE = "valuetype [System.Runtime]System.Range"
# The historical ledger joined the Byte closures alone. Keep its original
# labels separate from the four actual prior paths observed in the same run.
DECLARATIONS = {
    "06001CDA": (RO, "Length", "ORIGINAL", "", 96),
    "06001CDB": (RO, "IsEmpty", "NATIVE", "Binary/00030000", 19),
    "06001E7A": (RW, "Length", "NATIVE", "Binary/00020000", 71),
    "06001E7B": (RW, "IsEmpty", "NATIVE", "Binary/00030000", 10),
}
# Each tuple gives element, caller MemberRef, prior opcode, prior operand,
# number of sites including the entry, and actual calls across all five rows.
CLOSED = {
    "06001CDA": (
        ("Byte", "0A00061F", "20000", "06001CDA", 48, 1930),
        ("Char", "0A00098D", "10094", "00000004", 30, 2056),
        ("Int32", "0A00272F", "10007", "00000000", 15, 75),
        ("Object", "0A003C78", "100AC", "00000004", 6, 30),
        ("Single", "0A00524F", "10114", "00000002", 1, 5),
        ("String", "0A003C70", "100AC", "00000004", 3, 15),
        (TASK, "0A0046D6", "100DB", "00000007", 1, 5),
        (INT_TASK, "0A0046C7", "100DB", "00000007", 1, 5),
        (GEN, "0A0030E7", "10109", "0000000F", 3, 40),
        (PAUSE, "0A0030F1", "10109", "0000000F", 2, 10),
    ),
    "06001CDB": (
        ("Byte", "0A000622", "10087", "00030000", 4, 20),
        ("Char", "0A000990", "10094", "00000005", 2, 10),
        ("Int32", "0A00273E", "10017", "00000000", 2, 10),
        ("Object", "0A003C7C", "100AC", "00000005", 3, 15),
        ("Single", "0A005253", "10114", "00000003", 2, 10),
        ("String", "0A003C7B", "100AC", "00000005", 1, 5),
        (INT_TASK, "0A0046CA", "100DB", "00000008", 1, 5),
        (GEN, "0A0030E8", "10109", "00000010", 2, 10),
        (PAUSE, "0A0030F2", "10109", "00000010", 2, 10),
    ),
    "06001E7A": (
        ("Byte", "0A000620", "10087", "00020000", 28, 852),
        ("Char", "0A000991", "10094", "00000004", 14, 87),
        ("Int32", "0A0030A3", "10007", "00000000", 28, 765),
        ("Single", "0A005250", "10114", "00000002", 2, 10),
        (RANGE, "0A004347", "100AB", "00000009", 1, 5),
    ),
    "06001E7B": (
        ("Byte", "0A000623", "10087", "00030000", 6, 30),
        ("Char", "0A00098F", "10094", "00000005", 2, 10),
        ("Single", "0A005251", "10114", "00000003", 2, 10),
    ),
}
HANDLERS = {
    "10007": "SpanLength", "10017": "SpanIsEmpty", "10087": "Binary", "10094": "CharSpan",
    "100AB": "SpanSplit", "100AC": "ReferenceSpan", "100DB": "TaskSpan",
    "10109": "MemoryStatistics", "10114": "SingleBuffer",
}
NESTED_LENGTH = ("CharCases::Units", CORE_SHA, "06000E18", "IL_0009", "0A000273",
                 CORE_SHA, "06001CDA", RO + "::get_Length")


def check_nested(prior):
    # CoreLib's Char caller already uses the byte getter. Neither these
    # nested roots nor helper services belong to the direct promotion count.
    counts = Counter()
    for line in prior:
        if b"Span`1::get_" in line:
            fields = line[:-1].decode("ascii").split("\t")
            if fields[1] == CORE_SHA and fields[6] in CLOSED:
                require(line.endswith(b"\n") and len(fields) == 9 and tuple(fields[:-1]) == NESTED_LENGTH,
                        "unmatched nested getter")
                counts[fields[-1]] += 1
        yield line
    require(counts == {"enter": 200, "return": 200}, "wrong nested getter count")


def declaration(token):
    owner, name, old, legacy, _ = DECLARATIONS[token]
    result = "Int32" if name == "Length" else "Boolean"
    return dict(signed.DECLARATION, task="TASK-031", type=owner, name=name, kind="property",
                signature="cc=28 arity=0 required=0 ()->" + result, tokens=token, before=old,
                after=old, handler_ids=legacy)


@dataclass(frozen=True)
class Call:
    site: tuple
    token: str
    element: str
    opcode: str
    operand: str

    @property
    def target(self):
        owner, name, *_ = DECLARATIONS[self.token]
        return owner + "::get_" + name

    @property
    def moved(self):
        return self.opcode != "20000"

    @property
    def handler(self):
        return HANDLERS[self.opcode] + "/" + self.operand if self.moved else ""

    def dispatch(self, before):
        caller, il, _, _, entry, method = self.site
        if before and self.moved:
            return wire((caller, il, self.opcode, self.operand, entry, method))
        return wire((self.target, il, "20000", self.token, entry, method))

    def events(self):
        _, il, _, raw, entry, method = self.site
        frame = (entry, signed.IMAGE, method, il, raw, CORE_SHA, self.token, self.target)
        return [(*frame, "enter"), (*frame, "return")]


def inventory():
    path = ARCHIVE / "priority-sites.csv"
    require(digest(path) == ARCHIVE_SHA, "Priority caller archive changed")
    bindings, refs = {}, set()
    for token, closures in CLOSED.items():
        d = declaration(token)
        for element, raw, opcode, operand, _, _ in closures:
            closed = f"valuetype [System.Runtime]{d['type']}<{element}>"
            identity = priority.binding(d["assembly_identity"], d["type"], "get_" + d["name"],
                                        d["signature"].replace("cc=28 ", "cc=20 "), closed)
            require(identity not in bindings and raw not in refs, "duplicate getter closure")
            bindings[identity] = token, element, raw, opcode, operand
            refs.add(raw)
    calls = {}
    for row in rows(path):
        if row["binding"] not in bindings:
            require(row["token"] not in refs, "wrong binding for getter MemberRef")
            continue
        site = tuple(row[key] for key in priority.TRACE)
        token, element, raw, opcode, operand = bindings[row["binding"]]
        key = wire(site)
        require(key not in calls and site[2:4] == ("28", raw), "wrong or duplicate getter site")
        calls[key] = Call(site, token, element, opcode, operand)
    require(len(bindings) == 27 and len(calls) == 212, "missing getter closure or site")
    return calls


def check_counts(visits):
    sites, totals = Counter(), Counter()
    physical = defaultdict(set)
    for call, count in visits.items():
        require(count > 0, "unvisited getter")
        raw = call.site[3]
        sites[raw] += 1
        totals[raw] += count
        physical[call.token].add((call.site[5], call.site[1]))
    for token, closures in CLOSED.items():
        require(len(physical[token]) == DECLARATIONS[token][-1], f"wrong physical site count for {token}")
        for _, raw, _, _, wanted_sites, wanted_visits in closures:
            require((sites[raw], totals[raw]) == (wanted_sites, wanted_visits), f"wrong counts for {raw}")
    require(visits.total() == 6035 and sum(n for c, n in visits.items() if c.moved) == 4105,
            "wrong getter population")


def compare(left, right, prior, current, calls):
    current = iter(current)
    history = parse_events(csv.reader(preserved(prior, current), delimiter="\t"))
    visits = Counter()
    pending = None
    for line, (old, new) in enumerate(zip_longest(left, right), 1):
        require(old and new, f"dispatch length changed at {line}")
        if pending:
            call, pending = pending, None
            require(old == call.dispatch(True) and new == call.dispatch(False), f"wrong getter dispatch at {line}")
            if call.moved:
                for event in call.events():
                    require(next(current, None) == wire(event), f"wrong managed getter event at {line}")
            else:
                # Byte already ran IL. Preserve and re-identify its exact caller
                # and callee rows, including both image hashes and the raw operand.
                require(list(prior_root(history, signed.IMAGE)) == call.events(), f"changed Byte root at {line}")
            visits[call] += 1
            continue
        require(old == new, f"unrelated or caller dispatch changed at {line}")
        pending = calls.get(old)
        if b"\t2000" in old and old.split(b"\t")[2] in (b"20000", b"20001"):
            for _ in prior_root(history, signed.IMAGE):
                pass
    require(not pending and set(visits) == set(calls.values()), "missing getter dispatch")
    require(next(history, None) is None and next(current, None) is None, "extra managed event")
    check_counts(visits)
    return visits


def classify(table, visits):
    check_counts(visits)
    tasks, changes, seen = defaultdict(Counter), [], set()
    for row in table:
        row["before"] = row["after"]
        token = row["tokens"]
        relevant = row["type"] in (RO, RW) and row["name"] in ("Length", "IsEmpty")
        if row["module"] == "System.Private.CoreLib" and (relevant or set(token.split()) & CLOSED.keys()):
            require(token in CLOSED and token not in seen and row == declaration(token),
                    f"wrong previous declaration {token}")
            seen.add(token)
            group = {c: n for c, n in visits.items() if c.token == token}
            moved = sum(n for c, n in group.items() if c.moved)
            controls = sum(group.values()) - moved
            observed = "NATIVE+ORIGINAL" if controls else "NATIVE"
            handlers = sorted({c.handler for c in group if c.moved})
            row.update(after="ORIGINAL", handler_ids="")
            changes.append(dict(row, prior_handler=DECLARATIONS[token][3], observed_before=observed,
                                observed_handlers=" ".join(handlers), closures=len(CLOSED[token]),
                                entry_sites=len(group), physical_sites=DECLARATIONS[token][-1],
                                direct=moved, returns=moved, unwinds=0, retained_direct=controls,
                                retained_nested=200 if token == NESTED_LENGTH[6] else 0, events=moved * 2))
        tasks[row["task"]][row["after"]] += 1
    require(seen == CLOSED.keys(), "missing getter declaration")
    tasks["TOTAL"] = sum(tasks.values(), Counter())
    return changes, tasks


def replay(inputs, before, after):
    for name, expected in signed.INPUTS.items():
        require(digest(inputs / name) == expected, f"wrong Priority input {name}")
    check_capture(before, BEFORE)
    check_capture(after, AFTER)
    with (before / "audit.tsv").open("rb") as left, (after / "audit.tsv").open("rb") as right, \
            (before / "managed.tsv").open("rb") as prior, (after / "managed.tsv").open("rb") as current:
        return compare(left, right, check_nested(prior), current, inventory())


def project(index, visits, out):
    require(digest(index) == INDEX, "wrong batch-32 declarations")
    table = list(rows(index))
    changes, tasks = classify(table, visits)
    fields = ["NATIVE", "ORIGINAL", "NATIVE+ORIGINAL", "UNKNOWN"]
    ledger.write(out / "changes.csv", list(changes[0]), changes)
    ledger.write(out / "declarations.csv", list(table[0]), table)
    ledger.write(out / "by-task.csv", ["task", "declared", *fields],
                 ({"task": task, "declared": counts.total(), **{k: counts[k] for k in fields}}
                  for task, counts in sorted(tasks.items())))
    sites = [dict(definition=c.token, target=c.target, element=c.element, **dict(zip(priority.TRACE, c.site)),
                  prior_opcode=c.opcode, prior_operand=c.operand, prior_handler=c.handler, calls=n)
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
        print("PASS batch 33 compact tables")
        return
    if not all(values):
        parser.error("generation requires --input --index --before --after --out")
    require(not args.out.exists() and digest(args.index) == INDEX, "existing output or wrong batch-32 ledger")
    visits = replay(args.input, args.before, args.after)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        folder = Path(tmp) / "ledger"
        folder.mkdir()
        project(args.index, visits, folder)
        verify(folder)
        folder.rename(args.out)
    print("PASS batch 33, 4105 new and 1930 retained IL returns, 8210 new events, 27 closures, 4 properties")


if __name__ == "__main__":
    main()
