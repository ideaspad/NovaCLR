"""Compare range mutation and enumerator lifetime on the two priority hosts.

Run with --hosts DIR --runtime FX --out NEW and optional --baseline PREVIOUS.
The caller makes a second, valid insertion after each first call or catch.
"""
import argparse
from collections import Counter, defaultdict
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, digest
from decimal_scale import capture, parse_events
from list_add_linked import LIST, reference
from list_range_linked import APPEND, INSERT, SLOTS, TARGETS, native
from list_range_views import IMPL
from migration import require

BASE = ("SelfAppend", "SelfInsert", "SharedAppend", "SharedInsert", "PartitionAppend",
        "PartitionInsert", "Negative", "NegativeOpen")
FAULTS = {
    "ThrowOpen": "o", "ThrowFirstMove": "OmD", "ThrowNextMove": "OMCPMCPmD",
    "ThrowFirstRead": "OMcD", "ThrowNextRead": "OMCPMcD", "ThrowDispose": "OMCPMCPMCPMd",
    "ThrowMasked": "OMCPMCPmd",
}
# Number of successful mutations before exhaustion or a failing MoveNext.
QUERIES = {
    "AliasFilter": 1, "LastFilter": 1, "AliasSelect": 1, "FirstFilter": 0, "NextFilter": 2,
    "NextSelect": 1, "SkipFilter": 0, "CollectFilter": 3, "NegativeFilter": 0,
    "ReentrantFilter": 3, "DelayedFilter": 1, "PartitionFilter": 1,
}
NAMES = (*BASE, *FAULTS, *QUERIES, "Recovery")
APPENDS = {"SelfAppend", "SharedAppend", "PartitionAppend", "ThrowOpen", "ThrowNextMove",
           "ThrowFirstRead", "ThrowDispose", "AliasFilter", "NextFilter", "SkipFilter",
           "ReentrantFilter", "PartitionFilter"}
EXHAUSTED = {"SkipFilter", "CollectFilter", "ReentrantFilter"}


def cursor(frame, name, caller):
    append = frame.row[7] == APPEND
    sequence = []
    query = name in QUERIES
    for event in frame.events():
        row = event.row
        if row[1:3] != (CORE, frame.row[6]):
            continue
        if event.event in ("enter", "return"):
            site = ("IL_007E", "0A0012BD", CORE, "0600A450", LIST + "Add") if append else (
                "IL_00EE", "0A002061", CORE, "0600A478", LIST + "Insert")
            require(row[3:] == site, name + " unexpected nested method")
            sequence.append("P" if event.event == "enter" else "p")
            continue
        key = next((k for k, v in SLOTS.items() if row[4] == v[2]), None)
        require(key, name + " unknown iterator instruction")
        add_il, insert_il, operand, token, slot, rid = SLOTS[key]
        require(row[3] == f"IL_{add_il if append else insert_il:04X}", name + " iterator IL")
        service = (CORE, token)
        if event.event == "service" or (query and key == "M" and event.event.startswith("iterator")):
            require(row[5:7] == service and row[7].endswith("::" + slot), name + " iterator source")
        else:
            require(not query and event.event.startswith("callback") and
                    row[5:] == (caller, f"{0x06000000 + rid:08X}", "Source::" + slot), name + " callback")
        sequence.append((key, event.event))
    path = ("O" + "MCP" * QUERIES[name] + ("MD" if name in EXHAUSTED else "mD")
            if query else FAULTS[name])
    expected = []
    for letter in path:
        if letter == "P":
            expected.extend(("P", "p"))
            continue
        key = letter.upper()
        expected.append((key, "service"))
        if not query or key == "M":
            start = "iterator" if query else "callback"
            expected.extend(((key, start), (key, start + ("-return" if key == letter else "-unwind"))))
    require(sequence == expected and frame.outcome == ("return" if name in EXHAUSTED else "unwind"),
            name + " wrong service, mutation or cleanup order")


def check(values, trace, frames, caller, oracle, baseline=False):
    require(not native(trace), "native range dispatch")
    caller_hash = digest(caller)
    for name in NAMES:
        for x, expected in zip(INPUTS, oracle[name], strict=True):
            want = (-2147483648, 5) if baseline and name in QUERIES else (expected, 0)
            require(values[name, x] == want, f"{name} input {x} state or status")
    if baseline:
        return
    roots = defaultdict(list)
    nested = Counter()
    for frame in frames:
        if frame.row[7] not in TARGETS:
            continue
        name = frame.row[0][7:]
        require(frame.row[1] == caller_hash and frame.row[4].startswith("0A") and
                frame.row[5:7] == (CORE, TARGETS[frame.row[7]]), name + " wrong binding")
        if frame.row[2] == "06000009":
            require(name == "ReentrantFilter" and frame.row[7] == APPEND and frame.outcome == "return",
                    name + " wrong reentry")
            nested[name] += 1
        else:
            require(frame.row[2] == "0600000C", name + " wrong caller")
            roots[name].append(frame)
    require(nested == Counter(ReentrantFilter=3 * len(INPUTS)), "lost predicate reentry")
    for name in NAMES:
        require(len(roots[name]) == 2 * len(INPUTS), name + " missing public entries")
        for first, retry in zip(roots[name][::2], roots[name][1::2], strict=True):
            require(first.row[7] == (APPEND if name in APPENDS else INSERT) and
                    retry.row[7] == INSERT and retry.outcome == "return", name + " wrong retry")
            if name.startswith("Negative"):
                require(first.outcome == "unwind" and not any(e.row[6] == "0600A411" for e in first.events())
                        and [e.row[2:4] for e in first.events() if e.event == "throw"] == [("06002453", "IL_0008")],
                        name + " opened source before index check")
            elif name in QUERIES or name in FAULTS:
                cursor(first, name, caller_hash)
            else:
                require(first.outcome == "return", name + " unexpected exception")
    print("PASS partial state, versions, reentry and recovery", len(values), "rows")


def reject_corruption(path):
    lines = [line.split("\t") for line in path.read_text(encoding="utf-8").splitlines()]
    start = next(i for i, row in enumerate(lines) if row[-1] == "iterator")
    end = next(i for i, row in enumerate(lines) if row[-1] == "iterator-unwind")
    for i, field, value in ((start, 3, "IL_0000"), (start, 8, "callback"),
                            (end, 8, "iterator-return"), (end, 3, "IL_0000")):
        changed = lines[i].copy()
        changed[field] = value
        try:
            list(parse_events([*lines[:i], changed, *lines[i + 1:]]))
        except ValueError:
            continue
        raise ValueError("accepted mismatched iterator evidence")


def verify(hosts, runtime, out, baseline=None):
    out.mkdir(parents=True)
    require(subprocess.check_output(["dotnet", "--version"], cwd=out, text=True, timeout=60).strip() == "10.0.403",
            "wrong SDK")
    fx = [runtime / name for name in IMPL]
    require(all(digest(path) == IMPL[path.name] for path in fx), "wrong framework")
    source = Path(__file__).with_name("ListRangeState.cs").read_text(encoding="utf-8")
    caller, oracle = reference(out, "ListRangeState", source, NAMES)
    if baseline:
        check(*capture(baseline, fx[:-1], out, caller, "before", NAMES, oracle), caller, oracle, True)
        log = (out / "before.priority_plain.log").read_text(encoding="utf-8")
        require(log.count("unsupported insertion collection") == len(INPUTS) * len(QUERIES), "wrong baseline")
    for label, order in (("forward", fx[:-1]), ("reverse-linq", fx[::-1])):
        check(*capture(hosts, order, out, caller, label, NAMES, oracle), caller, oracle)
    reject_corruption(out / "forward.managed.tsv")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out", "baseline"):
        parser.add_argument("--" + option, type=Path, required=option != "baseline")
    verify(**{k: p.resolve() if p else None for k, p in vars(parser.parse_args()).items()})
