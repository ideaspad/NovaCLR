"""Check Priority batch 24 from .NET 10.0.14 plain/audit captures.

Run python -B tests/compat/bcl_audit/priority_readonly_remaining.py
--input PRIOR --index BATCH23/declarations.csv --before OLD --after NEW --out FRESH.
PRIOR needs Priority.dll, cases.tsv and trace.tsv. Both captures require plain/audit
logs and errors, audit.tsv and managed.tsv. --verify DIRECTORY checks compact tables
and digests only. Use Python 3.11+ from the repository root. Errors exit nonzero.
"""
import argparse
from collections import Counter, defaultdict
import csv
from itertools import zip_longest
from pathlib import Path
import tempfile

import priority_readonly as previous
from priority_extrema import check_capture, preserved
from priority_product import digest, ledger, parse_events, prior_root, require, rows, signed
from priority_readonly import ITEM, LENGTH, PROPERTIES, inventory


INDEX = "e2ad13314037b42cea8e55728090d25cede72de0a32b9b9cdaa6d5e5bc476fa1"
AUDIT = "5c27cfc102c64b44099135abeab469b536c4b777cbff9726c039f1af7fcf2714"
MANAGED = "96e31b07dd64276b8c1fff8d61894c4728a68f4d53029da88615e3af4346389f"
OUTPUTS = {
    "by-task.csv": "1d6dc6eec58d99befd5ab932c3941d6b41394061393acc2da17678f4e3fbe711",
    "changes.csv": "9eea7c4a81c48e0822bbd45c8bbc4e09ab48e5cd451f06b692763d244908b29f",
    "declarations.csv": "32535d83d9c4327211f4f0a09df6edf26e95f4f6fd68ac9b08b6fa45155097c9",
}
# MemberRef -> exact TypeSpec element, returns and unwinds. The pinned archive
# distinguishes shapes with identical handlers and entries in shared helpers.
MOVED = {
    "0A0030E9": ("valuetype [System.Runtime]System.GCGenerationInfo", 50, 15),
    "0A0030F0": ("valuetype [System.Runtime]System.TimeSpan", 10, 10),
    "0A003C76": ("Object", 50, 10),
    "0A003C6F": ("String", 25, 5),
    "0A0046C8": ("class [System.Runtime]System.Threading.Tasks.Task`1<Int32>", 5, 0),
    "0A0046D7": ("class [System.Runtime]System.Threading.Tasks.Task", 5, 0),
    "0A00524E": ("Single", 35, 5),
}
# Each out-of-bounds expression is visited by all five inputs. See
# MemoryStats32, ReferenceSpan, SpanRoots and VectorMore32 in Priority.
FAULTS = {
    ("06001155", "IL_007B"), ("06001155", "IL_009B"), ("06001156", "IL_0088"),
    ("0600115B", "IL_002A"), ("0600115B", "IL_0042"), ("0600153B", "IL_001D"),
    ("0600153B", "IL_0030"), ("0600176A", "IL_003F"), ("06001D00", "IL_0098"),
}


def migrated(call):
    raw = call.site[3]
    changed = call.token == ITEM and call.element not in ("Int32", "Char", "Byte")
    require(changed == (raw in MOVED) and (not changed or MOVED[raw][0] == call.element),
            f"wrong closed receiver at {call.site}")
    return changed


def physical(call):
    return call.site[5], call.site[1]


def compare(left, right, prior, current, calls):
    current = iter(current)
    history = parse_events(csv.reader(preserved(prior, current), delimiter="\t"))
    counts = Counter()
    pending = None
    for line, (old, new) in enumerate(zip_longest(left, right), 1):
        require(old and new, f"dispatch length changed at {line}")
        if pending:
            call, pending = pending, None
            location = physical(call)
            prior_visits = counts[call]
            counts[call] += 1
            if migrated(call):
                outcome = "unwind" if location in FAULTS else "return"
                require(old == call.dispatch("native"), f"wrong native receiver at {line}")
                require(new == call.dispatch(outcome), f"wrong getter dispatch at {line}")
                for event in call.events(outcome):
                    require(next(current, None) == event, f"wrong Item or child at dispatch {line}")
            else:
                require(old == new, f"retained getter changed at {line}")
                if call.token not in (ITEM, LENGTH):
                    require(old == call.dispatch("native"), f"wrong writable span at {line}")
                else:
                    fault = prior_visits >= previous.BEFORE_FAULT.get(location, 1 << 32)
                    outcome = "unwind" if fault else "return"
                    require(old == call.dispatch(outcome), f"wrong prior IL getter at {line}")
                    expected = [tuple(row.decode().rstrip("\n").split("\t")) for row in call.events(outcome)]
                    require(list(prior_root(history, signed.IMAGE)) == expected, f"wrong prior IL events at {line}")
            continue
        require(old == new, f"unrelated dispatch changed at {line}")
        pending = calls.get(old)
        if b"\t2000" in old and old.split(b"\t")[2] in (b"20000", b"20001"):
            for _ in prior_root(history, signed.IMAGE):
                pass
    require(not pending and counts.keys() == set(calls.values()), "missing getter or dispatch")
    require(next(history, None) is None and next(current, None) is None, "extra managed roots")
    return counts


def check_counts(counts):
    controls = Counter()
    for call, visits in counts.items():
        if migrated(call):
            # GenerationSizes indexes all five generation records on each input.
            expected = 25 if physical(call) == ("06001154", "IL_0054") else 5
            require(visits == expected, f"wrong getter count at {call.site}")
        else:
            controls[call.token, call.element] += visits
    require(controls == {(ITEM, "Byte"): 1845, (ITEM, "Char"): 1843, (ITEM, "Int32"): 495,
                         (LENGTH, "Byte"): 1930, ("06001E79", "Byte"): 2102, ("06001E7A", "Byte"): 852},
            "wrong retained getter counts")


def declaration(token):
    expected = previous.declaration(token)
    if token == ITEM:
        native = sorted({previous.ITEMS[elem] for elem, _, _ in MOVED.values()})
        expected["handler_ids"] = " ".join(native)
    elif token == LENGTH:
        expected.update(before="ORIGINAL", after="ORIGINAL", handler_ids="")
    return expected


def change(counts):
    check_counts(counts)
    entries = set()
    sites = defaultdict(Counter)
    receivers = defaultdict(Counter)
    for call, n in counts.items():
        if migrated(call):
            method, offset = physical(call)
            raw = call.site[3]
            outcome = "unwind" if (method, offset) in FAULTS else "return"
            sites[method, offset, raw][outcome] += n
            receivers[raw][outcome] += n
            entries.add(call.site[4])
    require(len(entries) == 20 and len(sites) == 41 and receivers.keys() == MOVED.keys(), "wrong Item coverage")
    for raw, (_, ok, bad) in MOVED.items():
        require(receivers[raw] == Counter({"return": ok, "unwind": bad}), f"wrong outcomes for {raw}")
    location_text = " ".join(f"{m}/{offset}/{raw}/{v['return']}/{v['unwind']}"
                             for (m, offset, raw), v in sorted(sites.items()))
    receiver_text = " ".join(f"{raw}/{v['return']}/{v['unwind']}" for raw, v in sorted(receivers.items()))
    row = declaration(ITEM)
    totals = sum(receivers.values(), Counter())
    ok, bad = totals["return"], totals["unwind"]
    return dict(row, after="ORIGINAL", handler_ids="", prior_handler=row["handler_ids"],
                direct=str(ok + bad), returns=str(ok), unwinds=str(bad), services=str(ok + bad),
                helper_entries=str(bad), events=str(3 * ok + 6 * bad), entries=str(len(entries)),
                physical_sites=str(len(sites)), receivers=receiver_text, sites=location_text)


def classify(table, counts):
    delta = change(counts)
    seen = set()
    tasks = defaultdict(Counter)
    for row in table:
        row["before"] = row["after"]
        token = row["tokens"]
        if row["module"] == "System.Private.CoreLib" and token in PROPERTIES:
            require(token not in seen and row == declaration(token), f"wrong span declaration {token}")
            seen.add(token)
            if token == ITEM:
                row.update(after=delta["after"], handler_ids=delta["handler_ids"])
        tasks[row["task"]][row["after"]] += 1
    require(seen == PROPERTIES.keys(), "missing span declaration")
    tasks["TOTAL"] = sum(tasks.values(), Counter())
    return [delta], tasks


def replay(inputs, before, after):
    for name, expected in signed.INPUTS.items():
        require(digest(inputs / name) == expected, f"wrong Priority input {name}")
    check_capture(before, (AUDIT, MANAGED))
    check_capture(after)
    with (before / "audit.tsv").open("rb") as left, (after / "audit.tsv").open("rb") as right, \
            (before / "managed.tsv").open("rb") as prior, (after / "managed.tsv").open("rb") as current:
        return compare(left, right, prior, current, inventory())


def project(index, visits, out):
    require(digest(index) == INDEX, "wrong batch-23 declarations")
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
        print("PASS batch 24 compact tables")
        return
    if not all(values):
        parser.error("generation requires --input --index --before --after --out")
    require(not args.out.exists(), "output already exists")
    require(digest(args.index) == INDEX, "wrong batch-23 declarations")
    visits = replay(args.input, args.before, args.after)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        folder = Path(tmp) / "ledger"
        folder.mkdir()
        project(args.index, visits, folder)
        verify(folder)
        folder.rename(args.out)
    print("PASS batch 24 Priority, 225 Item calls, 45 unwinds, 810 new events,"
          " 6113 previous IL getters, 2954 writable controls, one declaration")


if __name__ == "__main__":
    main()
