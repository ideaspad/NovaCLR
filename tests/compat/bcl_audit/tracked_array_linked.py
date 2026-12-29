"""TASK-028/031. Run with --runtime FRAMEWORK
--hosts HOSTS --out NEW and optionally --baseline PREVIOUS_HOSTS on x64.
The framework hashes, both C hosts and a .NET 10.0.14 SDK are required.
"""

import argparse
from collections import Counter
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from list_add_linked import reference, run
from migration import require
from value_array_linked import CLEAR, COPY, MOVE, RANGE, native, program


ROOTS = {
    "Prefix": (COPY, CLEAR),
    "Shift": (MOVE, MOVE, MOVE, RANGE),
    "SoleRoot": (MOVE, RANGE, RANGE),
    "Empty": (COPY, MOVE, CLEAR, RANGE),
    "MixedErrors": (MOVE, RANGE),
    "Reclaim": (MOVE, CLEAR, RANGE),
    "Batches": (MOVE, COPY, CLEAR, MOVE, MOVE),
    "Tails": (RANGE,) * 10,
}


def check_transfer(frame, owner):
    row = frame.row
    copy = row[6] in {COPY, MOVE}
    require(row[1] == owner and row[4].startswith("0A") and row[5] == CORE and
            row[7] == ("System.Array::Copy" if copy else "System.Array::Clear"), "invalid array identity")
    events = list(frame.events())
    require(events[0].event == "enter" and events[-1].event == "return", "incomplete array method")
    children = events[1:-1]
    require(all(event.row[1] == CORE and event.row[5] == CORE and
                event.event in {"enter", "return", "service"} for event in children), "invalid transfer dependency")
    entries = Counter(e.row[6] for e in children if e.event == "enter")
    require(entries["06008143"] == 1, "missing GC slot query")
    require(not (entries["06001EAB"] or entries["06001EAC"]), "raw SpanHelpers applied to GC slots")
    inner = "0600036C" if copy else "06001EB7"
    require(entries[inner] == 1 and any(e.event == "enter" and e.row[2] == row[6] and e.row[6] == inner
                                       for e in children), "missing original tracked transfer body")
    batched = row[0] == "Entry::Batches" and copy
    require(entries["0600036D"] == int(batched), "wrong batch branch")
    barriers = [e.row[6] for e in children if e.event == "service" and e.row[6] in {"06000360", "06003EAC"}]
    if batched:
        # Three two-chunk calls, then an identical-source call with no stores.
        require(len(barriers) in {0, 4}, "bad batch size")
    else:
        require(len(barriers) == (2 if copy else 0), "wrong number of barrier actions")
    require(barriers == ["06000360", "06003EAC"] * (len(barriers) // 2), "store and poll order")
    return len(barriers) // 2


def verify(args):
    args.out.mkdir(parents=True)
    fx = [args.runtime / name for name in IMAGES]
    require(all(digest(path) == IMAGES[path.name] for path in fx), "unexpected runtime images")
    source = program(args.source, "TrackedArrayCases", ROOTS)
    caller, rows = reference(args.out, "TrackedArray", source, tuple(ROOTS))
    owner = digest(caller)
    require(all((r - (x + 5) * 13) & 0xFFFFFFFF == 7 for r, x in zip(rows["Reclaim"], INPUTS, strict=True)),
            "reference did not observe retention followed by collection")
    expected = [("Entry::" + name, token) for name, bodies in ROOTS.items() for _ in INPUTS for token in bodies]
    trace, frames = run(args.hosts, fx[:1], args.out, caller, "without-core", rows)
    missing = native(trace)
    require(not frames and sum(missing.values()) == 37 * len(INPUTS), "unexpected missing-dependency trace")
    if args.baseline:
        trace, frames = run(args.baseline, fx, args.out, caller, "before", rows)
        require(not frames and native(trace) == missing, "unexpected baseline transfer")
    for group, images in (("forward", fx), ("reverse", fx[::-1])):
        trace, frames = run(args.hosts, images, args.out, caller, group, rows)
        require([(f.row[0], f.row[6]) for f in frames] == expected, "wrong transfer sequence")
        selected = Counter()
        batch_counts = []
        for frame in frames:
            row = frame.row
            copies = check_transfer(frame, owner)
            copy = row[6] in {COPY, MOVE}
            if row[0] == "Entry::Batches" and copy:
                batch_counts.append(copies)
            selected[row[0], row[2], row[3], "10024" if copy else "10025"] += 1
        require(batch_counts == [2, 2, 2, 0] * len(INPUTS), "wrong large or same-owner transfer")
        legacy = native(trace)
        require(not (legacy & selected) and legacy + selected == missing, "replayed or missing array site")
        require(sum(legacy.values()) == 4 * len(INPUTS) and all(key[0] == "Entry::MixedErrors" for key in legacy),
                "incorrect exception path")
    print("PASS original array barriers, overlapping batches, weak liveness, reclamation and recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path,
                        default=Path(__file__).resolve().parent / "array_input/TrackedArrayCases.cs.in",
                        help="use a replacement C# fixture (default: %(default)s)")
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    verify(parser.parse_args())
