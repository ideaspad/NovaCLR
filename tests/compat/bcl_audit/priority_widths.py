"""Verify the next CoreLib Priority delta against the ninth batch, using two existing captures.

Run from the checkout root. --index is the ninth-batch declarations.csv, --before
and --after contain Priority audit and managed TSVs and matching ordinary/audit logs.
The script requires all targeted native sites to become real Original IL frames.
"""
import argparse
from collections import Counter, defaultdict
from dataclasses import replace
import csv
from itertools import zip_longest
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path.cwd() / "tests/compat/bcl_audit"))
import priority_ledger as ledger
import char_cases
import integer_predicates
import decimal_relations
from linked_events import LinkedFrame, parse_events
from mixed_counts import ITEM, ITEMS
from mixed_returns import CORE_SHA
from report import ARCHIVE, KEY, baseline, digest, priority, require, rows
from scale_returns import _review_tree
from test_mixed_delta import prior_root, reject


INDEX = "f1eb6ae792f61978a712d1589b974c0014ce0d59f6611ffa804cdc0ddc595dd9"
AUDIT = "5453ab2d4570e7cffe0ff8c63eb834bda6617a382536816f1999d40b69700cd9"
EVENTS = "204b131f4a5deb3719134477fe0e4ca3c2f6c64a8802ac054add6cc2a2a1eb32"
LENGTH = "060009E2"
DECIMAL = {defn[1] for defn in decimal_relations.OPS.values()}
CHAR = {defn[0] for defn in char_cases.TARGETS.values()}
INTEGER = {token for tokens in integer_predicates.TYPES.values() for token in tokens}
TARGETS = DECIMAL | CHAR | INTEGER | {ITEM, LENGTH}


def inventory(index):
    selected = {tuple(row[k] for k in KEY): row for row in index
                if row["module"] == "System.Private.CoreLib" and row["tokens"] in TARGETS}
    require(len(selected) == len(TARGETS) == 44, "unexpected declaration keys")
    evidence = ARCHIVE / "evidence.csv"
    require(digest(evidence) == baseline.read_json(ARCHIVE / "preflight-summary.json")["evidence_sha256"],
            "wrong caller index")
    methods, bindings, keep = {}, {}, {}
    for witness in rows(evidence):
        row = selected.get(tuple(witness[k] for k in KEY))
        if not row or witness["source"] != "compat_priority":
            continue
        token = row["tokens"]
        instance = witness["instantiation"]
        if token == ITEM:
            require(instance == "valuetype [System.Runtime]System.ReadOnlySpan`1<Int32>", "wrong span witness")
            for elem, handler in ITEMS.items():
                if elem not in ("Int32", "Char"):
                    identity = priority.binding(witness["assembly_identity"], witness["type"],
                                                witness["member_ref"], witness["call_signature"],
                                                instance.replace("<Int32>", "<" + elem + ">"))
                    keep[identity] = handler
            instance = instance.replace("<Int32>", "<Char>")
        require(token not in methods and row["scope"] == "public" and row["static"] == "IL",
                "ambiguous declaration")
        method = witness["member_ref"]
        methods[token] = row["type"] + "::" + method
        binding = priority.binding(witness["assembly_identity"], witness["type"], method,
                                   witness["call_signature"], instance)
        require(binding not in bindings, "duplicate binding")
        bindings[binding] = token
    sites = ARCHIVE / "priority-sites.csv"
    summary = baseline.read_json(ARCHIVE / "priority-summary.json")
    require(digest(sites) == summary["sites_sha256"], "caller sites drift")
    calls, retained = {}, {}
    for row in rows(sites):
        if row["binding"] in keep:
            key = tuple(row[k] for k in priority.TRACE)
            require(key not in retained and key[2] == "28", "wrong retained span call")
            retained[key] = keep[row["binding"]]
        token = bindings.get(row["binding"])
        if token:
            key = tuple(row[k] for k in priority.TRACE)
            require(key not in calls and key[2] in (("28", "6F") if token == LENGTH else ("28",))
                    and key[3].startswith("0A"), "unexpected call site")
            calls[key] = token
    require(set(calls.values()) == methods.keys() == TARGETS, "unobserved declaration")
    require(set(retained.values()) == set(keep.values()), "missing retained handler")
    return summary["dll_sha256"], methods, calls, retained


def check_children(root):
    entry, _, _, _, _, _, token, method = root.row
    if token == ITEM:
        _review_tree(root, defaultdict(set), Counter(), Counter(), Counter(), Counter())
        return
    require(root.outcome == "return", "unexpected fault")
    if token in DECIMAL:
        require(len(root.children) == 1, "comparison did not call VarDecCmp")
        common = root.children[0]
        require(isinstance(common, LinkedFrame) and common.outcome == "return" and
                common.row == (entry, CORE_SHA, token, "IL_0004", "06000473", CORE_SHA,
                               "06000473", "System.Decimal+DecCalc::VarDecCmp"), "wrong comparison subtree")
        _review_tree(common, defaultdict(set), Counter(), Counter(), Counter(), Counter())
    elif token in CHAR:
        children = char_cases.TARGETS[method.split("::")[1]][2]
        require(len(root.children) == len(children), "wrong Char call count")
        for frame, (pos, name) in zip(root.children, children, strict=True):
            callee = char_cases.TARGETS[name][0]
            require(isinstance(frame, LinkedFrame) and frame.outcome == "return" and not frame.children
                    and frame.row == (entry, CORE_SHA, token, f"IL_{pos:04X}", callee, CORE_SHA,
                                      callee, "System.Char::" + name), "wrong Char child")
    else:
        require(not root.children, "unexpected nested call")


def check_change(pending, image, token, name, dispatch, frame):
    _, site, _, raw, entry, caller = pending
    require(isinstance(frame, LinkedFrame) and
            frame.row == (entry, image, caller, site, raw, CORE_SHA, token, name)
            and frame.outcome == "return", f"wrong managed root {pending}, expected {token}")
    require(dispatch == f"{name}\t{site}\t20000\t{token}\t{entry}\t{caller}\n".encode(),
            f"wrong return pair {pending}")
    check_children(frame)


def compare(before, after, index):
    require(digest(before / "audit.tsv") == AUDIT and digest(before / "managed.tsv") == EVENTS,
            "expected ninth-batch evidence")
    for folder in before, after:
        for name in "plain.log", "audit.log":
            require(digest(folder / name) == "92c36897a1a31c5eb42832a0a6e72d931be80774d0251bf299d623acabb48c8d",
                    f"wrong host results {folder / name}")
    image, methods, calls, retained = inventory(index)
    old_direct, old_nested = ledger.managed(before, image)
    added, kept = Counter(), Counter()
    prior = parse_events(ledger.delta.read(before))
    hits, sites, entries = Counter(), set(), set()
    pending = None
    with (after / "managed.tsv").open(encoding="utf-8", newline="") as events, \
            (before / "audit.tsv").open("rb") as old, (after / "audit.tsv").open("rb") as new:
        frames = parse_events(csv.reader(events, delimiter="\t"))
        for i, (a, b) in enumerate(zip_longest(old, new), 1):
            require(a and b, f"dispatch count mismatch at {i}")
            if pending:
                token = calls[pending]
                name = methods[token]
                owner, site, _, raw, entry, caller = pending
                oldrow = a.decode().rstrip().split("\t")
                require(oldrow[:2] + oldrow[4:] == [owner, site, entry, caller] and
                        65536 < int(oldrow[2], 16) < 131072, f"missing native dispatch {i} {pending}")
                frame = next(frames, None)
                args = pending, image, token, name
                check_change(*args, b, frame)
                if not hits[token]:
                    reject(check_change, *args, a, frame)
                    reject(check_change, *args, b, replace(frame, outcome="unwind"))
                    reject(check_change, *args, b, replace(frame, row=frame.row[:4] + ("00000000",) + frame.row[5:]))
                    if frame.children:
                        reject(check_change, *args, b, replace(frame, children=()))
                hits[token] += 1
                for child in frame.children:
                    if isinstance(child, LinkedFrame):
                        for event in child.events():
                            if event.event == "enter":
                                added[ledger.MODULES[event.row[5]], event.row[6]] += 1
                sites.add(pending)
                entries.add(entry)
                pending = None
                continue
            require(a == b, f"unrelated change at {i} {a!r} {b!r}")
            if b"\t28\t0A" in a or b"\t6F\t0A" in a:
                site = tuple(a.decode().rstrip().split("\t"))
                if site in calls:
                    pending = site
                elif site in retained:
                    kept[site] += 1
            elif b"\t2000" in a and a.split(b"\t")[2] in (b"20000", b"20001"):
                require(list(prior_root(prior, image)) == list(prior_root(frames, image)),
                        f"previous managed subtree changed at {i}")
        require(not pending and sites == calls.keys() and not next(prior, None) and not next(frames, None),
                "incomplete previous or current call stream")
    # Other closed receivers are pinned by the previous dispatch digest and
    # equality of every secondary dispatch outside the promoted sites.
    require(kept.keys() == retained.keys() and kept.total() == 2070, "missing retained span receivers")
    require(set(added) <= set(old_direct + old_nested) |
            {("System.Private.CoreLib", token) for token in hits}, "unclassified new nested definition")
    print("PASS", i, "dispatches", hits.total(), "transitions", len({(s[5], s[1]) for s in sites}),
          "physical sites", len(entries), "roots", added.total(), "new nested calls")
    return hits, old_nested, added, set(retained.values()), kept.total()


def main(args):
    require(digest(args.index) == INDEX, "wrong ninth-batch declarations")
    index = list(rows(args.index))
    hits, nested, added, handlers, retained = compare(args.before, args.after, index)
    changed, tasks = [], defaultdict(Counter)
    for row in index:
        row["before"] = row["after"]
        token = row["tokens"]
        if row["module"] == "System.Private.CoreLib" and token in hits:
            old = row["handler_ids"]
            if token == ITEM:
                require(row["before"] == "NATIVE+ORIGINAL" and hits[token] == 1843,
                        "unexpected ReadOnlySpan.Char migration")
                require(set(old.split()) == handlers | {ITEMS["Char"]}, "missing other closed receiver handlers")
                row["handler_ids"] = " ".join(sorted(handlers))
            else:
                require(row["before"] == "NATIVE" and old, "unexpected native inventory")
                row.update(after="ORIGINAL", handler_ids="")
            key = row["module"], token
            changed.append(dict(row, direct=hits[token], nested_before=nested[key],
                                nested_after=nested[key] + added[key], retained=retained if token == ITEM else 0,
                                prior_handler=ITEMS["Char"] if token == ITEM else old))
        tasks[row["task"]][row["after"]] += 1
    require(len(changed) == len(TARGETS), "wrong number of changed declarations")
    require(not args.out.exists(), "output already exists")
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        folder = Path(tmp) / "delta"
        folder.mkdir()
        ledger.write(folder / "changes.csv", list(changed[0]), changed)
        ledger.write(folder / "declarations.csv", list(index[0]), index)
        tasks["TOTAL"] = sum(tasks.values(), Counter())
        fields = ["NATIVE", "ORIGINAL", "NATIVE+ORIGINAL", "UNKNOWN"]
        ledger.write(folder / "by-task.csv", ["task", "declared", *fields],
                     ({"task": task, "declared": counts.total(), **{k: counts[k] for k in fields}}
                      for task, counts in sorted(tasks.items())))
        print(tasks["TOTAL"])
        with (folder / "outputs.sha256").open("x", encoding="utf-8", newline="\n") as log:
            for file in sorted(folder.glob("*.csv")):
                print(digest(file), file.name, sep="  ", file=log)
        folder.rename(args.out)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("index", "before", "after", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    main(parser.parse_args())

