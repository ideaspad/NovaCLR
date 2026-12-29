"""Replay Priority and an independent subset with System.Collections against batch ten.

Run from the checkout root. Only the main capture updates the declaration index.
The second capture uses the eleven roots of the List<Int32> getters.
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
from priority_widths import (CORE_SHA, LinkedFrame, _review_tree, digest, ledger, parse_events,
                             prior_root, reject, require, rows)


IMAGE = "c024e216bd3dc56da2ff72e0b3be0b71fa6f367485f1f0c565cc342ab7153fc0"
INDEX = "5d45abe69cc219ca06857d1f11eab966e7772abdb34a9adcd17617e2db1d189d"
MAIN = ("92c36897a1a31c5eb42832a0a6e72d931be80774d0251bf299d623acabb48c8d",
        "5162d25407e1d146643a6be96651a1ac43d6c49e374f407b2ce6fd0c28dabd8d",
        "19d51b689921db5d1fdfa9ba8df9608ebe70ae0a3894bbdd9076bca92aafbeb7")
LIST = ("bdc0229161fe873564d51b1897f87da3ff31b407b786016a1c181c5e60ed9416",
        "3bc4d8744c1e6c0d0c6bb41c89f01061e5ccb0b83c04143ef16b32024e32c5dd",
        "ac717ca0a205a4cbe4a953f809b8b9ae503b98e6e69fd3672f0134787627918e")
SUBSET = "bcb4e42dfd56827c8329c0334a1e851c0a9501f4ddb30b52c0857b0e7710a5c0"
# Raw references, actual CoreLib definitions and old handlers in the pinned image.
DECIMAL = {
    "0A0015B8": ("060003A2", "System.Decimal::Equals", "100C7", "0000000B"),
    "0A0015BA": ("0600039F", "System.Decimal::CompareTo", "100C7", "0000000A"),
}
OWNER = "System.Collections.Generic.List`1::"
CAPACITY = {"0A002BA6": ("0600A443", OWNER + "get_Capacity", "100B8", "00000005")}


# MemberRefs in the frozen client, including unchanged overloads and setters.
# Last two fields are observed direct visits with three and four images respectively.
WATCH = {
    "0A0015B8": ("Decimal.Equals(Decimal)", 5, 0),
    "0A0015BA": ("Decimal.CompareTo(Decimal)", 5, 0),
    "0A001618": ("Decimal.Equals(Object)", 15, 0),
    "0A001619": ("Decimal.CompareTo(Object)", 15, 0),
    "0A0015C2": ("Decimal.Equals(Decimal,Decimal)", 5, 0),
    "0A002D69": ("Math.BigMul(UInt64,UInt64,UInt64&)", 5, 0),
    "0A002BA6": ("List<Int32>.get_Capacity", 85, 85),
    "0A002BDB": ("List<Int32>.set_Capacity", 10, 5),
    "0A0008E6": ("List<Int32>.get_Count", 90, 90),
    "0A000ACD": ("List<Int32>.Add", 270, 50),
}


def check_change(call, definition, data, frame):
    _, site, _, operand, entry, caller = call
    token, name, _, _ = definition
    expected = (entry, IMAGE, caller, site, operand, CORE_SHA, token, name)
    require(data == f"{name}\t{site}\t20000\t{token}\t{entry}\t{caller}\n".encode(),
            f"wrong return dispatch {call}")
    require(isinstance(frame, LinkedFrame) and frame.row == expected and frame.outcome == "return",
            f"wrong receiver frame {call}")
    if operand in CAPACITY:
        require(not frame.children, "unexpected getter children")
        return
    require(len(frame.children) == 1, "wrong number of comparison children")
    child = frame.children[0]
    require(isinstance(child, LinkedFrame) and child.outcome == "return"
            and child.row == (entry, CORE_SHA, token, "IL_0003", "06000473", CORE_SHA, "06000473",
                              "System.Decimal+DecCalc::VarDecCmp"), "expected instance comparison")
    _review_tree(child, defaultdict(set), Counter(), Counter(), Counter(), Counter())


def replay(before, after, *, collections):
    result, trace, managed = LIST if collections else MAIN
    targets = CAPACITY if collections else DECIMAL
    for folder in before, after:
        for program in ("plain", "audit"):
            require(digest(folder / (program + ".log")) == result and
                    not (folder / (program + ".err")).stat().st_size, f"wrong results in {folder}")
        if collections:
            require(digest(folder / "cases.tsv") == SUBSET, "wrong eleven-root subset")
    require(digest(before / "audit.tsv") == trace and digest(before / "managed.tsv") == managed,
            "wrong tenth-batch baseline")
    pending = watched = None
    pairs = Counter()
    hits, seen, nested = Counter(), set(), Counter()
    sites, roots = set(), set()
    with (before / "audit.tsv").open("rb") as left, (after / "audit.tsv").open("rb") as right, \
            (before / "managed.tsv").open(encoding="utf8", newline="") as old_events, \
            (after / "managed.tsv").open(encoding="utf8", newline="") as new_events:
        prior = parse_events(csv.reader(old_events, delimiter="\t"))
        current = parse_events(csv.reader(new_events, delimiter="\t"))
        for line, (a, b) in enumerate(zip_longest(left, right), 1):
            require(a and b, f"dispatch length changed at {line}")
            if watched:
                older = a.split(b"\t")[2:4]
                newer = b.split(b"\t")[2:4]
                pairs[watched, b"/".join(older).decode(), b"/".join(newer).decode()] += 1
                watched = None
            if pending:
                owner, site, _, raw, entry, caller = pending
                definition = targets[raw]
                token, _, handler, tag = definition
                require(a == f"{owner}\t{site}\t{handler}\t{tag}\t{entry}\t{caller}\n".encode(),
                        f"unexpected prior handler at {line}")
                frame = next(current, None)
                check_change(pending, definition, b, frame)
                if not hits[token]:
                    reject(check_change, pending, definition, a, frame)
                    reject(check_change, pending, definition, b, replace(frame, outcome="unwind"))
                    other = frame.row[:4] + ("0A000001",) + frame.row[5:]
                    reject(check_change, pending, definition, b, replace(frame, row=other))
                    if frame.children:
                        reject(check_change, pending, definition, b, replace(frame, children=()))
                for event in frame.events():
                    if event.event == "enter" and event.row[1] == CORE_SHA:
                        nested[event.row[5:7]] += 1
                hits[token] += 1
                sites.add((caller, site))
                roots.add(entry)
                pending = None
                continue
            require(a == b, f"unrelated dispatch changed at {line}: {a!r} {b!r}")
            if b"\t28\t0A" in a or b"\t6F\t0A" in a:
                raw = a.split(b"\t")[3].decode()
                if raw in WATCH:
                    watched = raw
                if raw in targets:
                    pending = tuple(a.decode().rstrip().split("\t"))
                    require(pending[2] == ("6F" if collections else "28"), "unexpected opcode")
            elif b"\t2000" in a and a.split(b"\t")[2] in (b"20000", b"20001"):
                old = list(prior_root(prior, IMAGE))
                require(old == list(prior_root(current, IMAGE)), f"prior subtree changed at {line}")
                seen.update(row[5:7] for row in old if len(row) == 8 or row[8] == "enter")
        require(not pending and next(prior, None) is None and next(current, None) is None,
                "unmatched dispatch or tree")
    expected = {"0600A443": 85} if collections else {"060003A2": 5, "0600039F": 5}
    require(hits == expected and set(nested) <= seen, "unexpected new direct or nested definition")
    require((len(sites), len(roots)) == ((17, 7) if collections else (2, 1)), "unexpected call sites")
    print("PASS", "List" if collections else "Priority", line, "dispatches", hits.total(),
          "direct changes", len(sites), "sites", len(roots), "roots", nested.total(), "nested entries")
    expected = {k: v[2 if collections else 1] for k, v in WATCH.items() if v[2 if collections else 1]}
    require(not watched and len(pairs) == len(expected) and {k[0]: v for k, v in pairs.items()} == expected,
            "wrong visits to receiver controls")
    profile = [dict(group="list" if collections else "main", operand=key, method=WATCH[key][0],
                    previous=old, current=new, visits=count) for (key, old, new), count in sorted(pairs.items())]
    return hits, profile


def project(index, hits, profile, out):
    require(digest(index) == INDEX, "wrong tenth-batch declaration inventory")
    table = list(rows(index))
    tasks, changes = defaultdict(Counter), []
    for row in table:
        row["before"] = row["after"]
        token = row["tokens"]
        if row["module"] == "System.Private.CoreLib" and token in hits:
            require(row["type"] == "System.Decimal" and row["task"] == "TASK-034"
                    and row["before"] == "NATIVE" and row["signature"].startswith("cc=20 "),
                    "expected native instance receiver")
            previous = row["handler_ids"]
            row.update(after="ORIGINAL", handler_ids="")
            changes.append(dict(row, direct=hits[token], prior_handler=previous))
        tasks[row["task"]][row["after"]] += 1
    require(len(changes) == len(hits) == 2, "incorrect declaration count")
    tasks["TOTAL"] = sum(tasks.values(), Counter())
    fields = ["NATIVE", "ORIGINAL", "NATIVE+ORIGINAL", "UNKNOWN"]
    ledger.write(out / "profiles.csv", list(profile[0]), profile)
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
    hits, profile = replay(args.before, args.after, collections=False)
    _, extra = replay(args.list_before, args.list_after, collections=True)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        folder = Path(tmp) / "ledger"
        folder.mkdir()
        project(args.index, hits, profile + extra, folder)
        folder.rename(args.out)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("index", "before", "after", "list-before", "list-after", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    main(parser.parse_args())

