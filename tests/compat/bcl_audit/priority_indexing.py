"""Replay the batch-twelve Priority changes against the batch-eleven ledger.

Run from the checkout root. --index is the previous declarations.csv.
--before and --after hold both host logs and both raw evidence streams.
"""

import argparse
from collections import Counter, defaultdict
import csv
from dataclasses import replace
from itertools import zip_longest
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path.cwd() / "tests/compat/bcl_audit"))
from priority_widths import (CORE_SHA, LinkedFrame, digest, ledger, parse_events,
                             prior_root, reject, require, rows)


IMAGE = "c024e216bd3dc56da2ff72e0b3be0b71fa6f367485f1f0c565cc342ab7153fc0"
INDEX = "7581da357f7f2f57b1c0124d92c189f46f267c8e496046598714b90f61abc4e0"
TRACE = "ccf9125647ae260c4308164a8041baabd3aa824c90782ecfe3d588465e3e897c"
MANAGED = "1cb5a9ebae8443efdd955da82e90ee1aef1470de5b52d544d3a899801f2eb138"
RESULT = "92c36897a1a31c5eb42832a0a6e72d931be80774d0251bf299d623acabb48c8d"
# MemberRef -> exact wrapper and nested MethodDef in the locked framework.
POWER = {
    "0A003752": ("SByte", "06001D30", "06002CEC", "100E5", "00002F04"),
    "0A003766": ("Byte", "06000DB2", "06002CED", "100E5", "00002F05"),
    "0A003774": ("Int16", "060015FC", "06002CEC", "100E5", "00002F06"),
    "0A003788": ("UInt16", "06002783", "06002CED", "100E5", "00002F07"),
    "0A003796": ("Int32", "0600168E", "06002CEC", "10003", "0000000D"),
    "0A0037AA": ("UInt32", "06002814", "06002CED", "100E5", "00002F09"),
    "0A0037B8": ("Int64", "06001720", "06002CEE", "100E5", "00002F0A"),
    "0A0037CC": ("UInt64", "060028A5", "06002CEF", "100E5", "00002F0B"),
}
CHARS = "060009E1"
TARGETS = {raw: (token, "System." + kind + "::IsPow2", code, tag)
           for raw, (kind, token, _, code, tag) in POWER.items()}
TARGETS["0A000025"] = (CHARS, "System.String::get_Chars", "1000E", "00000000")
RETAIN = {"0A002D78": ("06002CEC", "00002F08"),
          "0A002D79": ("06002CEE", "00002F0A"),
          "0A002D7E": ("06002CEF", "00002F0B")}


def expected_children(entry, raw, outcome):
    if raw in POWER:
        _, token, child, _, _ = POWER[raw]
        require(outcome == "return", "unexpected power predicate fault")
        edge = (entry, CORE_SHA, token, "IL_0001", child, CORE_SHA, child, "System.Numerics.BitOperations::IsPow2")
        return [edge + ("enter",), edge + ("return",)]
    if outcome == "return":
        return [(entry, CORE_SHA, CHARS, "IL_0016", "2B0001BF", CORE_SHA, "06008364",
                 "System.Runtime.CompilerServices.Unsafe::Add", "service")]
    thrower = "06002449"
    name = "System.ThrowHelper::ThrowIndexOutOfRangeException"
    edge = (entry, CORE_SHA, CHARS, "IL_0009", thrower, CORE_SHA, thrower, name)
    return [edge + ("enter",),
            (entry, CORE_SHA, thrower, "IL_0000", "060015B8", CORE_SHA, "060015B8",
             "System.IndexOutOfRangeException::.ctor", "service"),
            (entry, CORE_SHA, thrower, "IL_0005", "00000000", CORE_SHA, thrower, name, "throw"),
            edge + ("unwind",)]


def check_change(call, data, frame):
    _, site, _, raw, entry, caller = call
    token, name, _, _ = TARGETS[raw]
    expected = (entry, IMAGE, caller, site, raw, CORE_SHA, token, name)
    require(isinstance(frame, LinkedFrame) and frame.row == expected and frame.outcome in ("return", "unwind"),
            f"wrong original method {call}")
    code = "20000" if frame.outcome == "return" else "20001"
    require(data == f"{name}\t{site}\t{code}\t{token}\t{entry}\t{caller}\n".encode(),
            f"wrong return dispatch {call}")
    events = [event.row + (event.event,) for event in frame.events()]
    require(events == [expected + ("enter",), *expected_children(entry, raw, frame.outcome),
                       expected + (frame.outcome,)], f"wrong service or nested method {call}")


def replay(before, after):
    for folder in before, after:
        for program in ("plain", "audit"):
            require(digest(folder / (program + ".log")) == RESULT and
                    not (folder / (program + ".err")).stat().st_size, f"wrong results in {folder}")
    require(digest(before / "audit.tsv") == TRACE and digest(before / "managed.tsv") == MANAGED,
            "wrong batch-eleven baseline")
    pending = None
    direct, nested, kept, faults = Counter(), Counter(), Counter(), Counter()
    sites, roots, checked = set(), set(), set()
    with (before / "audit.tsv").open("rb") as left, (after / "audit.tsv").open("rb") as right, \
            (before / "managed.tsv").open(encoding="utf8", newline="") as old_events, \
            (after / "managed.tsv").open(encoding="utf8", newline="") as new_events:
        prior = parse_events(csv.reader(old_events, delimiter="\t"))
        current = parse_events(csv.reader(new_events, delimiter="\t"))
        for line, (a, b) in enumerate(zip_longest(left, right), 1):
            require(a and b, f"dispatch length changed at {line}")
            if pending:
                owner, site, _, raw, entry, caller = pending
                if raw in RETAIN:
                    child, tag = RETAIN[raw]
                    require(a == b == f"{owner}\t{site}\t100E5\t{tag}\t{entry}\t{caller}\n".encode(),
                            f"wrong direct BitOperations call {line}")
                    kept[child] += 1
                    pending = None
                    continue
                token, _, handler, tag = TARGETS[raw]
                require(a == f"{owner}\t{site}\t{handler}\t{tag}\t{entry}\t{caller}\n".encode(),
                        f"unexpected prior handler at {line}")
                frame = next(current, None)
                check_change(pending, b, frame)
                if (token, frame.outcome) not in checked:
                    reject(check_change, pending, a, frame)
                    reject(check_change, pending, b, replace(frame, children=()))
                    other = frame.row[:4] + ("0A000001",) + frame.row[5:]
                    reject(check_change, pending, b, replace(frame, row=other))
                    checked.add((token, frame.outcome))
                direct[token] += 1
                if frame.outcome == "unwind":
                    faults[token] += 1
                if raw in POWER:
                    nested[frame.children[0].row[6]] += 1
                sites.add((caller, site))
                roots.add(entry)
                pending = None
                continue
            require(a == b, f"unrelated dispatch changed at {line}: {a!r} {b!r}")
            if b"\t28\t0A" in a or b"\t6F\t0A" in a:
                raw = a.split(b"\t")[3].decode()
                if raw in TARGETS or raw in RETAIN:
                    pending = tuple(a.decode().rstrip().split("\t"))
                    require(pending[2] == ("6F" if raw == "0A000025" else "28"), "unexpected opcode")
            elif b"\t2000" in a and a.split(b"\t")[2] in (b"20000", b"20001"):
                require(list(prior_root(prior, IMAGE)) == list(prior_root(current, IMAGE)),
                        f"prior subtree changed at {line}")
        require(not pending and next(prior, None) is None and next(current, None) is None,
                "unmatched dispatch or tree")
    expected = {v[1]: 5 for v in POWER.values()}
    expected[CHARS] = 258115
    require(direct == expected and kept == {v[0]: 5 for v in RETAIN.values()}, "unexpected direct counts")
    require(nested == Counter(item[2] for item in POWER.values() for _ in range(5)), "wrong nested overloads")
    print("PASS", line, "dispatches", direct.total(), "direct changes", len(sites), "sites",
          len(roots), "roots", nested.total(), "nested predicates", faults.total(), "unwinds")
    return direct, nested, kept, faults


def project(index, counts, out):
    require(digest(index) == INDEX, "wrong receiver declaration inventory")
    direct, nested, kept, faults = counts
    table = list(rows(index))
    tasks, changes = defaultdict(Counter), []
    for row in table:
        row["before"] = row["after"]
        token = row["tokens"]
        if row["module"] == "System.Private.CoreLib" and (token in direct or token in nested):
            previous = row["handler_ids"]
            require(row["scope"] == "public" and row["static"] == "IL", "wrong declared source")
            if token in direct:
                require(row["before"] == "NATIVE" and previous, "wrong direct declaration")
                row.update(after="ORIGINAL", handler_ids="")
            elif kept[token]:
                require(row["before"] == "NATIVE" and previous, "missing direct BitOperations handler")
                row.update(after="NATIVE+ORIGINAL")
            else:
                require(token == "06002CED" and row["before"] == "UNKNOWN" and not previous,
                        "wrong prior UInt32 helper")
                row.update(after="ORIGINAL")
            changes.append(dict(row, direct=direct[token], nested=nested[token], retained=kept[token],
                                unwinds=faults[token], prior_handler=previous))
        tasks[row["task"]][row["after"]] += 1
    require(len(changes) == len(direct) + len(nested) == 13, "incorrect declaration count")
    tasks["TOTAL"] = sum(tasks.values(), Counter())
    fields = ["NATIVE", "ORIGINAL", "NATIVE+ORIGINAL", "UNKNOWN"]
    ledger.write(out / "changes.csv", list(changes[0]), changes)
    ledger.write(out / "declarations.csv", list(table[0]), table)
    ledger.write(out / "by-task.csv", ["task", "declared", *fields],
                 ({"task": task, "declared": counts.total(), **{k: counts[k] for k in fields}}
                  for task, counts in sorted(tasks.items())))
    print("Priority only", tasks["TOTAL"])
    with (out / "outputs.sha256").open("x", encoding="utf8", newline="\n") as log:
        for file in sorted(out.glob("*.csv")):
            print(digest(file), file.name, sep="  ", file=log)


def main(args):
    require(not args.out.exists(), "output already exists")
    counts = replay(args.before, args.after)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        folder = Path(tmp) / "ledger"
        folder.mkdir()
        project(args.index, counts, folder)
        folder.rename(args.out)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("index", "before", "after", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    main(parser.parse_args())

