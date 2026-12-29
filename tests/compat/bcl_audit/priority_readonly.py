"""Replay Priority batch nineteen offline with Python 3.11+ from the checkout root.

python -B tests/compat/bcl_audit/priority_readonly.py --input PRIOR --index EXTREMA/declarations.csv
    --before Q18 --after JOINT --out FRESH
python -B tests/compat/bcl_audit/priority_readonly.py --verify docs/evidence/bcl-readonly

PRIOR supplies Priority.dll, cases.tsv and trace.tsv. Each capture needs plain/audit
logs and errors, audit.tsv and managed.tsv. Compact verification checks the two small
tables and manifest without inferring execution from them. Errors exit nonzero.
"""
import argparse
from collections import Counter, defaultdict
import csv
from dataclasses import dataclass
from itertools import zip_longest
from pathlib import Path
import tempfile

from priority_extrema import OUTPUTS as EXTREMA, check_capture, preserved
from priority_product import CORE_SHA, digest, ledger, parse_events, prior_root, require, rows, signed
from priority_widths import ARCHIVE, ITEMS, priority
from char_byte_tables import ITEM, LENGTH, helper_events


INDEX = EXTREMA["declarations.csv"]
AUDIT = "cebfc2a6c7787e554774478e69ad25fb2431542fb31840e0dab77cf142afaba9"
MANAGED = "b8f2ac54a5bc7c6f9c3c8317636b5f042819ac0bcef81624f7b3c684a3be7e10"
ARCHIVE_SHA = "ac7bd97c28f51a9a451bcc0b860579723fc031409c405fca745a5c630acfc068"
# Independent exceptions from Priority/ByteSpan19.cs (negative or empty),
# StackBytes32.cs (empty tail), and StaticByteSpan27.cs ("abc"u8 indexed by
# consumer.c inputs 0, 1, -1, Int32.MinValue, Int32.MaxValue). Each site executes
# once per input. Values give the number of successes before the first fault.
BEFORE_FAULT = {
    ("060002F6", "IL_004B"): 0, ("060002F6", "IL_006B"): 0,
    ("060002F6", "IL_0088"): 0, ("06001824", "IL_0074"): 0,
    ("06001848", "IL_0010"): 2,
}
OUTPUTS = {
    "by-task.csv": "5bd4c93ecb406b1ff228062b8883ba027922d31dff6b7a7f7cf76ad14b0b045c",
    "changes.csv": "5ddc00a052a8fc465969d0a18cc496cec63c435619d50046f683a93c65275b92",
    "declarations.csv": "c996f823ea4d2c9ad0f29c972cab287a2245a3084af6c79fbc946f337971c148",
}
RO = "System.ReadOnlySpan`1"
RW = "System.Span`1"
ITEM_SIG = "cc=28 arity=0 required=1 (Int32)->"
LENGTH_SIG = "cc=28 arity=0 required=0 ()->Int32"
# Declaring type, property, reference signature, Byte MemberRef, prior dispatches.
PROPERTIES = {
    ITEM: (RO, "Item", ITEM_SIG + "modreq([System.Runtime]System.Runtime.InteropServices.InAttribute) !0&",
           "0A00067B", 1845),
    LENGTH: (RO, "Length", LENGTH_SIG, "0A00061F", 1930),
    "06001E79": (RW, "Item", ITEM_SIG + "!0&", "0A0005EA", 2102),
    "06001E7A": (RW, "Length", LENGTH_SIG, "0A000620", 852),
}
NATIVE = {"Binary": "10087", "MemoryStatistics": "10109", "ReferenceSpan": "100AC",
          "SingleBuffer": "10114", "TaskSpan": "100DB"}
BINARY = {"Item": "Binary/000D0000", "Length": "Binary/00020000"}


def declaration(token):
    owner, name, signature, _, _ = PROPERTIES[token]
    state = "NATIVE+ORIGINAL" if token == ITEM else "NATIVE"
    handlers = {BINARY[name]}
    if token == ITEM:
        handlers.update(tag for tag in ITEMS.values() if tag.split("/")[0] in NATIVE)
    return dict(signed.DECLARATION, task="TASK-031", type=owner, kind="property", name=name,
                signature=signature, tokens=token, before=state, after=state, handler_ids=" ".join(sorted(handlers)))


def wire(fields):
    return ("\t".join(fields) + "\n").encode()


@dataclass(frozen=True)
class Call:
    site: tuple
    token: str
    element: str

    @property
    def moved(self):
        return self.token in (ITEM, LENGTH) and self.element == "Byte"

    @property
    def target(self):
        return RO + "::get_" + PROPERTIES[self.token][1]

    @property
    def handler(self):
        if self.element == "Byte":
            return BINARY[PROPERTIES[self.token][1]]
        if self.element not in ("Char", "Int32"):
            return ITEMS[self.element]
        return ""

    def dispatch(self, outcome):
        owner, site, _, _, entry, method = self.site
        if outcome == "native":
            family, operand = self.handler.split("/")
            opcode = NATIVE[family]
        else:
            owner, operand = self.target, self.token
            opcode = "20001" if outcome == "unwind" else "20000"
        return wire((owner, site, opcode, operand, entry, method))

    def events(self, outcome):
        _, site, _, raw, entry, method = self.site
        frame = (entry, signed.IMAGE, method, site, raw, CORE_SHA, self.token, self.target)
        yield wire((*frame, "enter"))
        if self.token == ITEM:
            for child in helper_events(entry, outcome == "unwind"):
                yield wire(child)
        yield wire((*frame, outcome))


def inventory():
    """Join the frozen caller archive by closed TypeSpec, not by a shared Binary handler."""
    bindings = {}
    for token, (owner, name, signature, _, _) in PROPERTIES.items():
        for elem in ITEMS if token == ITEM else ("Byte",):
            closed = f"valuetype [System.Runtime]{owner}<{elem}>"
            binding = priority.binding(signed.DECLARATION["assembly_identity"], owner, "get_" + name,
                                       signature.replace("cc=28 ", "cc=20 "), closed)
            require(binding not in bindings, "duplicate closed receiver")
            bindings[binding] = token, elem
    path = ARCHIVE / "priority-sites.csv"
    require(digest(path) == ARCHIVE_SHA, "wrong Priority site archive")
    calls = {}
    for row in rows(path):
        if row["binding"] not in bindings:
            continue
        token, elem = bindings[row["binding"]]
        site = tuple(row[k] for k in priority.TRACE)
        key = wire(site)
        require(key not in calls and site[2] == "28" and site[3].startswith("0A"), "invalid getter site")
        if elem == "Byte":
            require(site[3] == PROPERTIES[token][3], "wrong Byte MemberRef")
        calls[key] = Call(site, token, elem)
    require(len(calls) == 399 and {(s.token, s.element) for s in calls.values()} == set(bindings.values()),
            "missing getter sites")
    return calls


def compare(left, right, prior, current, calls):
    current = iter(current)
    history = parse_events(csv.reader(preserved(prior, current), delimiter="\t"))
    visits = Counter()
    bounds = Counter()
    pending = None
    for line, (old, new) in enumerate(zip_longest(left, right), 1):
        require(old and new, f"dispatch length changed at {line}")
        if pending:
            call, pending = pending, None
            previous = "native" if call.handler else "return"
            require(old == call.dispatch(previous), f"wrong prior dispatch at {line}")
            if call.moved:
                physical = (call.site[5], call.site[1])
                outcome = "return"
                if physical in BEFORE_FAULT:
                    require(call.token == ITEM, f"wrong throwing getter at {line}")
                    if bounds[physical] >= BEFORE_FAULT[physical]:
                        outcome = "unwind"
                    bounds[physical] += 1
                require(new == call.dispatch(outcome), f"wrong IL dispatch at {line}")
                for event in call.events(outcome):
                    require(next(current, None) == event, f"wrong getter or child at dispatch {line}")
                visits[call, outcome] += 1
                continue
            visits[call, previous] += 1
        require(old == new, f"control or unrelated dispatch changed at {line}")
        pending = calls.get(old)
        if b"\t2000" in old and old.split(b"\t")[2] in (b"20000", b"20001"):
            for _ in prior_root(history, signed.IMAGE):
                pass
    require(not pending and {s for s, _ in visits} == set(calls.values()), "missing getter or dispatch")
    require(next(history, None) is None and next(current, None) is None, "extra managed roots")
    return visits, bounds


def replay(inputs, before, after):
    for name, expected in signed.INPUTS.items():
        require(digest(inputs / name) == expected, f"wrong Priority input {name}")
    check_capture(before, (AUDIT, MANAGED))
    check_capture(after)
    with (before / "audit.tsv").open("rb") as left, (after / "audit.tsv").open("rb") as right, \
            (before / "managed.tsv").open("rb") as prior, (after / "managed.tsv").open("rb") as current:
        visits, bounds = compare(left, right, prior, current, inventory())
    require(bounds == {site: 5 for site in BEFORE_FAULT}, "wrong readonly bounds coverage")
    return visits


def change(token, visits):
    sites = defaultdict(Counter)
    entries, retained = set(), set()
    for (call, outcome), count in visits.items():
        if call.token != token:
            continue
        if call.moved:
            _, offset, _, _, entry, method = call.site
            sites[method, offset][outcome] += count
            entries.add(entry)
        elif outcome == "native":
            retained.add(call.handler)
    # Count one open-generic declaration regardless of how many closed callers
    # have migrated. Keep all other observed native handlers for this property.
    row = declaration(token)
    old = row["handler_ids"]
    require(retained == set(old.split()) - {BINARY[row["name"]]}, "wrong remaining getter handlers")
    status = "NATIVE+ORIGINAL" if retained else "ORIGINAL"
    counts = sum(sites.values(), Counter())
    ok, faults = counts["return"], counts["unwind"]
    require(ok + faults == PROPERTIES[token][4] and faults == (23 if token == ITEM else 0),
            "wrong readonly getter coverage")
    details = " ".join(f"{method}/{offset}/{v['return']}/{v['unwind']}"
                       for (method, offset), v in sorted(sites.items()))
    return dict(row, after=status, handler_ids=" ".join(sorted(retained)), prior_handler=old,
                member_ref=PROPERTIES[token][3], receiver="Byte", direct=str(ok + faults), returns=str(ok),
                unwinds=str(faults), services=str(ok + faults if token == ITEM else 0), helper_entries=str(faults),
                events=str(3 * ok + 6 * faults if token == ITEM else 2 * ok),
                entries=str(len(entries)), physical_sites=str(len(sites)), sites=details)


def classify(table, visits):
    counts = Counter()
    for (call, outcome), n in visits.items():
        counts[call.token if call.element == "Byte" else outcome] += n
    expected = {token: p[4] for token, p in PROPERTIES.items()}
    require(counts == {**expected, "native": 225, "return": 2338}, "wrong closed receiver counts")
    changes = {token: change(token, visits) for token in (ITEM, LENGTH)}
    seen = set()
    tasks = defaultdict(Counter)
    for row in table:
        row["before"] = row["after"]
        token = row["tokens"]
        if row["module"] == "System.Private.CoreLib" and token in PROPERTIES:
            require(token not in seen and row == declaration(token), f"wrong getter declaration {token}")
            seen.add(token)
            if token in changes:
                delta = changes[token]
                row.update(after=delta["after"], handler_ids=delta["handler_ids"])
        tasks[row["task"]][row["after"]] += 1
    require(seen == PROPERTIES.keys(), "missing getter declaration")
    tasks["TOTAL"] = sum(tasks.values(), Counter())
    return list(changes.values()), tasks


def project(index, visits, out):
    require(digest(index) == INDEX, "wrong batch-eighteen declarations")
    table = list(rows(index))
    delta, tasks = classify(table, visits)
    fields = ["NATIVE", "ORIGINAL", "NATIVE+ORIGINAL", "UNKNOWN"]
    ledger.write(out / "changes.csv", list(delta[0]), delta)
    ledger.write(out / "declarations.csv", list(table[0]), table)
    ledger.write(out / "by-task.csv", ["task", "declared", *fields],
                 ({"task": task, "declared": c.total(), **{k: c[k] for k in fields}}
                  for task, c in sorted(tasks.items())))
    with (out / "outputs.sha256").open("x", encoding="utf8", newline="\n") as log:
        for file in sorted(out.glob("*.csv")):
            print(digest(file), file.name, sep="  ", file=log)


def verify(folder):
    manifest = (folder / "outputs.sha256").read_text(encoding="utf8").splitlines()
    require(manifest == [f"{sha}  {name}" for name, sha in OUTPUTS.items()], "wrong output manifest")
    for name, sha in OUTPUTS.items():
        path = folder / name
        if name != "declarations.csv" or path.exists():
            require(digest(path) == sha, f"wrong output digest for {name}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    keys = ("input", "index", "before", "after", "out")
    for key in (*keys, "verify"):
        parser.add_argument("--" + key, type=Path)
    args = parser.parse_args()
    values = [getattr(args, key) for key in keys]
    if args.verify:
        if any(values):
            parser.error("compact verification and generation are separate modes")
        verify(args.verify)
        print("PASS batch nineteen compact tables")
        return
    if not all(values):
        parser.error("generation requires --input --index --before --after --out")
    require(not args.out.exists(), "output already exists")
    require(digest(args.index) == INDEX, "wrong batch-eighteen declarations")
    visits = replay(args.input, args.before, args.after)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        folder = Path(tmp) / "ledger"
        folder.mkdir()
        project(args.index, visits, folder)
        verify(folder)
        folder.rename(args.out)
    print("PASS batch nineteen Priority, 3775 readonly roots, 23 unwinds, 9464 events,"
          " 2954 writable controls, 2 declarations")


if __name__ == "__main__":
    main()
