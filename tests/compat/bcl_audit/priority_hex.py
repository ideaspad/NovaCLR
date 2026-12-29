"""Replay the batch-thirteen Priority changes against the batch-twelve ledger.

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
INDEX = "643f8c9b6473946ce14e156be74289cec6d966c888fe2ecd0ab0ca213d26260c"
TRACE = "d4fdfc50f4c73900a71d198a985557c6e7a542200a85624c4f2417a2f02df391"
MANAGED = "cdd14b49feeec67344ece5a77651ee884312a9e00f9703f320ed072410e9ebaa"
RESULT = "92c36897a1a31c5eb42832a0a6e72d931be80774d0251bf299d623acabb48c8d"
# MemberRef in the fixed caller, IL site, legacy tag, public method, private helper.
HEX = {
    "0A000951": ("IL_002F", "03", "06000E31", "IsAsciiHexDigit", "06002B4B", "IsHexChar"),
    "0A000952": ("IL_003C", "04", "06000E33", "IsAsciiHexDigitLower", "06002B4D", "IsHexLowerChar"),
    "0A000953": ("IL_0049", "05", "06000E32", "IsAsciiHexDigitUpper", "06002B4C", "IsHexUpperChar"),
}
ENTRY = "CharCases::Ascii"
CALLER = "0600034C"


def check_change(raw, data, frame):
    site, _, token, method, child, name = HEX[raw]
    target = "System.Char::" + method
    expected = (ENTRY, IMAGE, CALLER, site, raw, CORE_SHA, token, target)
    helper = (ENTRY, CORE_SHA, token, "IL_0001", child, CORE_SHA, child, "System.HexConverter::" + name)
    require(data == f"{target}\t{site}\t20000\t{token}\t{ENTRY}\t{CALLER}\n".encode(),
            "wrong wrapper return " + method)
    require(isinstance(frame, LinkedFrame) and frame.row == expected and frame.outcome == "return"
            and len(frame.children) == 1, "wrong wrapper " + method)
    call = frame.children[0]
    require(isinstance(call, LinkedFrame) and call.row == helper and call.outcome == "return"
            and not call.children, "wrong HexConverter call " + method)


def replay(before, after):
    for folder in before, after:
        for program in ("plain", "audit"):
            require(digest(folder / (program + ".log")) == RESULT and
                    not (folder / (program + ".err")).stat().st_size, f"wrong results in {folder}")
    require(digest(before / "audit.tsv") == TRACE and digest(before / "managed.tsv") == MANAGED,
            "wrong batch-twelve baseline")
    pending = None
    direct, nested = Counter(), Counter()
    with (before / "audit.tsv").open("rb") as left, (after / "audit.tsv").open("rb") as right, \
            (before / "managed.tsv").open(encoding="utf8", newline="") as old_events, \
            (after / "managed.tsv").open(encoding="utf8", newline="") as new_events:
        prior = parse_events(csv.reader(old_events, delimiter="\t"))
        current = parse_events(csv.reader(new_events, delimiter="\t"))
        for line, (a, b) in enumerate(zip_longest(left, right), 1):
            require(a and b, f"dispatch length changed at {line}")
            if pending:
                site, old, token, _, child, _ = HEX[pending]
                require(a == f"{ENTRY}\t{site}\t1005E\t000000{old}\t{ENTRY}\t{CALLER}\n".encode(),
                        f"unexpected prior handler at {line}")
                frame = next(current, None)
                check_change(pending, b, frame)
                if not direct[token]:
                    reject(check_change, pending, a, frame)
                    reject(check_change, pending, b, replace(frame, children=()))
                    reject(check_change, pending, b, replace(frame, outcome="unwind"))
                    prior_call = frame.children[0]
                    changed = replace(prior_call, row=prior_call.row[:3] + ("IL_0002",) + prior_call.row[4:])
                    reject(check_change, pending, b, replace(frame, children=(changed,)))
                direct[token] += 1
                nested[child] += 1
                pending = None
                continue
            require(a == b, f"unrelated dispatch changed at {line}: {a!r} {b!r}")
            if b"\t28\t0A00095" in a:
                raw = a.split(b"\t")[3].decode()
                if raw in HEX:
                    site = HEX[raw][0]
                    require(a == f"{ENTRY}\t{site}\t28\t{raw}\t{ENTRY}\t{CALLER}\n".encode(),
                            f"wrong raw call site {line}")
                    pending = raw
            elif b"\t2000" in a and a.split(b"\t")[2] in (b"20000", b"20001"):
                require(list(prior_root(prior, IMAGE)) == list(prior_root(current, IMAGE)),
                        f"prior subtree changed at {line}")
        require(not pending and next(prior, None) is None and next(current, None) is None,
                "unmatched dispatch or tree")
    require(direct == {v[2]: 50 for v in HEX.values()} and nested == {v[4]: 50 for v in HEX.values()},
            "unexpected direct or nested counts")
    print("PASS", line, "dispatches", direct.total(), "direct changes", nested.total(), "nested entries")
    return direct, nested


def project(index, counts, out):
    require(digest(index) == INDEX, "wrong batch-twelve declaration inventory")
    direct, nested = counts
    lookup = {v[2]: v for v in HEX.values()}
    table = list(rows(index))
    tasks, changes = defaultdict(Counter), []
    for row in table:
        row["before"] = row["after"]
        token = row["tokens"]
        if row["module"] == "System.Private.CoreLib":
            require(not set(token.split()) & nested.keys(), "unexpected public helper declaration")
            if token in direct:
                site, tag, _, name, helper, method = lookup[token]
                previous = row["handler_ids"]
                require(row["scope"] == "public" and row["static"] == "IL" and row["before"] == "NATIVE"
                        and row["task"] == "TASK-032" and row["type"] == "System.Char" and row["name"] == name
                        and row["signature"] == "cc=00 arity=0 required=1 (Char)->Boolean"
                        and previous == "Char/000000" + tag, "wrong direct declaration " + name)
                row.update(after="ORIGINAL", handler_ids="")
                changes.append(dict(row, site=site, direct=direct[token], prior_handler=previous,
                                    helper_token=helper, helper="System.HexConverter::" + method,
                                    helper_entries=nested[helper]))
        tasks[row["task"]][row["after"]] += 1
    require(len(changes) == len(direct) == 3, "incorrect declaration count")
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

