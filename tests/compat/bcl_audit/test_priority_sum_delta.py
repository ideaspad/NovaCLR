"""Replay and mutate a complete --promote all Priority Sum capture offline.

From the checkout root: python -B tests/compat/bcl_audit/test_priority_sum_delta.py --capture NEW
NEW is the output of priority_sum_delta.py --promote all, with original TSVs.
Pass --list-add if the capture used that option. It checks both Add and Sum,
including their relative order and the builder that retains native dispatch.
Python 3.11+, no host required. Exit zero checks the selected route shape and negative
controls only. The primary command independently checks input and host provenance.
"""
import argparse
from collections import Counter
from itertools import chain
import json
from pathlib import Path

from priority_sum_delta import (BUILDER_ADD, LIST_ADD, SUM, add_counts, compare, frozen, logs,
                                parse_events, public, reject, require, rows)


def check_tree(events, list_add=False):
    stats = Counter()
    for root in parse_events(events):
        if list_add and root.row[4] == LIST_ADD:
            continue  # compare already checked this complete tree against its call site.
        entered = [e.row for e in root.events() if e.event == "enter"]
        span = any(r[6] == "06000113" for r in entered)
        require(span == (root.row[2] in ("06000F7E", "06000F86")), "wrong list branch")
        faults = [e.row for e in root.events() if e.event == "throw"]
        if root.outcome == "unwind":
            require(len(faults) == 1 and faults[0][1:4] == (public.CORE, "0600167F", "IL_0002"),
                    "wrong physical checked addition throw")
        operations = [r[6] for r in entered if r[5] == public.CORE and
                      r[6] in ("060016AE", "060016B0", "0600167F")]
        require(operations == ["060016AE"] + ["060016B0", "0600167F"] * (len(operations) // 2),
                "wrong zero, CreateChecked or checked addition order")
        items = (len(operations) - 1) // 2
        if span:
            require(items == (2 if root.outcome == "unwind" else 5), "wrong list traversal")
            stats["span"] += 1
        else:
            services = [e.row[6] for e in root.events() if e.event == "service" and
                        e.row[6] in ("0600A411", "0600A147", "0600A412", "060015A4")]
            require(services == ["0600A411"] + ["0600A147", "0600A412"] * items +
                    ["0600A147", "060015A4"], "wrong iteration or missing cleanup")
            stats["enumerator"] += 1
        stats["items"] += items
    require(stats == {"span": 10, "enumerator": 80, "items": 213}, "wrong S1 traversal totals")


def add_controls(old, stream, events, dll, selected):
    # Revert one Add marker, then falsely promote its native builder alias.
    i = next(i for i, row in enumerate(stream) if row[3] == LIST_ADD)
    j = next(i for i, row in enumerate(stream) if row[3] == BUILDER_ADD)
    broken = stream.copy()
    broken[i + 1] = old[i + 1]
    reject(compare, old, broken, events, dll, selected, True)
    broken = stream.copy()
    handler = stream[i + 1]
    site = stream[j]
    broken[j + 1] = (handler[0], site[1], *handler[2:4], *site[4:])
    reject(compare, old, broken, events, dll, selected, True)

    # Alter a matched enter/return pair without changing its identity or count.
    shifted = [e[:3] + ("IL_0035",) + e[4:] if e[6] == "0600A451" else e for e in events]
    reject(compare, old, stream, shifted, dll, selected, True)
    frames = list(parse_events(events))
    first = next(i for i, frame in enumerate(frames) if frame.row[4] == LIST_ADD and frame.children)
    blocks = [[e.row + (e.event,) for e in frame.events()] for frame in frames]
    trimmed = blocks.copy()
    trimmed[first] = [blocks[first][0], blocks[first][-1]]
    reject(compare, old, stream, list(chain.from_iterable(trimmed)), dll, selected, True)
    if selected:
        # Exchange adjacent Add and Sum trees. The order within each family
        # remains intact, so a checker processing two independent lists misses it.
        k = next(k for k in range(len(frames) - 1)
                 if {frames[k].row[4], frames[k + 1].row[4]} == {LIST_ADD, SUM})
        blocks[k], blocks[k + 1] = blocks[k + 1], blocks[k]
        reject(compare, old, stream, list(chain.from_iterable(blocks)), dll, selected, True)


def replay(folder, list_add=False):
    locked = frozen.report.baseline.read_json(frozen.ARCHIVE / "priority-summary.json", frozen.SUMMARY)
    dll = locked["dll_sha256"]
    require(json.loads((folder / "inputs.json").read_text(encoding="utf8"))["Priority.dll"] == dll,
            "wrong caller")
    require(frozen.digest(folder / "before.tsv") ==
            "7dc16dbb193aa36f5a81ef650a31dc1ab3451b558719efed83f440b8cd6ef6ee", "wrong prior visits")
    old = rows(folder / "before.tsv")
    entries = sorted({r[4] for r in old})
    targets = {r for r in old if r[3] == SUM}
    for label in ("standard", "missing", "complete"):
        capture = folder / label
        logs(capture, entries)
        stream = rows(capture / "audit.tsv")
        events = rows(capture / "managed.tsv")
        selected = targets if label == "complete" else set()
        enabled = list_add and label != "standard"
        compare(old, stream, events, dll, selected, enabled)
        reject(compare, old, stream, events, dll, targets - selected, enabled)
        if list_add:
            wanted = {"empty": 10, "fast": 20} if enabled else {"native": 30}
            require(add_counts(stream) == dict(wanted, builder_native=15), "wrong Add routes")
            reject(compare, old, stream, events, dll, selected, not enabled)
            if enabled:
                add_controls(old, stream, events, dll, selected)
    check_tree(events, list_add)
    # The first selected entry has deferred callbacks in all five visits.
    start = next(i for i, row in enumerate(stream) if row[3] == SUM)
    end = next(i for i in range(start + 1, len(stream)) if stream[i][5] == stream[start][5])
    require(end > start + 2, "missing callback window")
    for j in (start + 2, end):
        broken = stream.copy()
        broken[start + 1], broken[j] = broken[j], broken[start + 1]
        reject(compare, old, broken, events, dll, targets, list_add)
    for token in ("0A0039D9", "0A00029C"):
        broken = stream.copy()
        j = next(j for j, row in enumerate(stream) if row[3] == token)
        broken[j + 1] = public.prior.replacement(broken[j], "return")
        reject(compare, old, broken, events, dll, targets, list_add)
    for token in ("0A000043", "0A000026", "0A000027"):
        reject(compare, old, stream, [e for e in events if e[4] != token], dll, targets, list_add)
    reject(check_tree, [e for e in events if e[6] != "0600A412"], list_add)
    if list_add:
        print("PASS joint Add controls, 10 initial allocations, 20 fast paths, 15 native builder calls")
    print("PASS Priority Sum controls, 80 enumerations, 10 spans, 213 checked additions")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--capture", required=True, type=Path)
    parser.add_argument("--list-add", action="store_true")
    opts = parser.parse_args()
    replay(opts.capture, opts.list_add)
