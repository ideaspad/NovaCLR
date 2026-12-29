"""Run with --hosts HOSTS --runtime FRAMEWORK
--out NEW and optionally --baseline HOSTS_AFTER_TRACKED_VALUES on x64.
The Cast case verifies the checked prefix and subsequent widening copy.
"""

import argparse
from collections import Counter
from pathlib import Path

from array_cast_linked import copy_frame

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from list_add_linked import reference, run
from migration import require
from tracked_array_linked import check_transfer
from value_array_linked import CLEAR, COPY, MOVE, RANGE, native, program


FAULT = "throw"
MISMATCH = "mismatch"
CAST = "cast"
ROOTS = {
    "Prefix": (COPY, CLEAR),
    "Shift": (MOVE, MOVE, MOVE, RANGE),
    "Empty": (COPY, MOVE, CLEAR, RANGE),
    "Erased": (MOVE, RANGE),
    "ObjectSlots": (MOVE, COPY, CLEAR, RANGE),
    "RuntimeIdentity": (COPY, RANGE, COPY, RANGE, MISMATCH),
    "Closed": (MOVE, CLEAR),
    "ClearFaults": (FAULT, FAULT, FAULT, RANGE),
    "Errors": (MISMATCH, FAULT, MOVE, RANGE),
    "Reclaim": (MOVE, CLEAR, RANGE),
    "Batches": (MOVE, COPY, CLEAR, MOVE, MOVE),
    "Cast": (CAST, MOVE),
}


def fault(frame, owner):
    require(frame.outcome == "unwind" and frame.row[1] == owner and frame.row[4].startswith("0A") and
            frame.row[5:] == (CORE, RANGE, "System.Array::Clear"), "wrong clear failure identity")
    events = list(frame.events())[1:-1]
    require(all(e.row[1] == CORE and e.row[5] == CORE for e in events), "foreign helper")
    require(not any(e.row[6] in {"06001EB7", "06001EAC"} for e in events), "write before range failure")
    helper = "06002449"
    require([(e.row[2], e.row[3], e.row[6], e.event) for e in events[-4:]] == [
        (RANGE, "IL_0064", helper, "enter"),
        (helper, "IL_0000", "060015B8", "service"),
        (helper, "IL_0005", helper, "throw"),
        (RANGE, "IL_0064", helper, "unwind"),
    ], "wrong range exception origin or order")


def rejected(hosts, images, out, caller, group, oracle, expected):
    actual, trace, frames = capture(hosts, images, out, caller, group, tuple(oracle), oracle)
    require(not frames, group + " unexpected partial linked call")
    for name, values in oracle.items():
        for x, value in zip(INPUTS, values, strict=True):
            sentinel = 2147483647 if value == -2147483648 else -2147483648
            require(actual[name, x] == (sentinel, expected), f"{group} {name} {x} {actual[name, x]}")
    return native(trace)


def verify(args):
    args.out.mkdir(parents=True)
    fx = [args.runtime / name for name in IMAGES]
    require(all(digest(path) == IMAGES[path.name] for path in fx), "unexpected framework")
    names = tuple(ROOTS)
    source = program(args.source, "ClassArrayCases", names)
    caller, rows = reference(args.out, "ClassArray", source, names)
    owner = digest(caller)
    require(all((v - (x + 26) * 7) & 0xFFFFFFFF == 7 for x, v in zip(INPUTS, rows["Reclaim"], strict=True)),
            "weak liveness oracle did not observe release")
    rejected(args.hosts, fx[:1], args.out, caller, "without-core", rows, 5)
    if args.baseline:
        require(not rejected(args.baseline, fx, args.out, caller, "before", rows, 3), "baseline reached a writer")
    expected = [("Entry::" + name, body) for name, calls in ROOTS.items() for _ in INPUTS for body in calls]
    for group, images in (("forward", fx), ("reverse", fx[::-1])):
        trace, frames = run(args.hosts, images, args.out, caller, group, rows)
        require([(frame.row[0], frame.row[6] if frame.outcome == "return" else
                  FAULT if frame.row[6] == RANGE else CAST if frame.row[0] == "Entry::Cast" else MISMATCH)
                 for frame in frames] == expected, "wrong array root sequence")
        counts = []
        for frame in frames:
            if frame.row[0] == "Entry::Cast":
                copy_frame(frame, owner, -3 if frame.row[6] == COPY else "bulk")
            elif frame.outcome == "unwind" and frame.row[6] != RANGE:
                copy_frame(frame, owner, "reject")
            elif frame.outcome == "unwind":
                fault(frame, owner)
            else:
                stores = check_transfer(frame, owner)
                if frame.row[0] == "Entry::Batches" and frame.row[6] in {COPY, MOVE}:
                    counts.append(stores)
        require(counts == [2, 2, 2, 0] * len(INPUTS), "lost or repeated bulk stores")
        calls = Counter()
        for (name, _, _, kind), count in native(trace).items():
            calls[name, kind] += count
        require(calls == {("Entry::ClearFaults", "10025"): len(INPUTS),
                          ("Entry::Errors", "10024"): 3 * len(INPUTS)}, "unexpected fallback or replay")
    print("PASS same-type reference vectors, precise barriers, bounds, unwind and GC")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path,
                        default=Path(__file__).resolve().parent / "array_input/ClassArrayCases.cs.in",
                        help="use a replacement C# fixture (default: %(default)s)")
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    verify(parser.parse_args())
