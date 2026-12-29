"""Check original CoreLib transfer paths for local reference matrices on x64.

Use --hosts HOSTS --runtime FRAMEWORK --out NEW. The optional --baseline
takes the two hosts from the revision before reference matrix transfer.
"""

import argparse
from collections import Counter
from pathlib import Path

from class_array_linked import rejected
from decimal_cases import CORE, IMAGES, INPUTS, digest
from list_add_linked import reference, run
from matrix_shape_linked import LENGTH, check_dimensions
from migration import require
from tracked_array_linked import check_transfer
from value_array_linked import CLEAR, COPY, MOVE, RANGE, native, program


THROW = "throw"
ROOTS = {
    "ClearRange": (RANGE, CLEAR),
    "ClearBound": (RANGE, RANGE),
    "ClearLimits": (THROW, THROW, THROW, RANGE),
    "ClearSingle": (THROW, RANGE),
    "ClearEmpty": (RANGE, CLEAR, THROW),
    "ClearReclaim": (RANGE,),
    "Prefix": (COPY, CLEAR),
    "Overlap": (MOVE, MOVE),
    "Widen": (MOVE, CLEAR),
    "Partial": (THROW, CLEAR),
    "Errors": (MOVE,),
    "CrossZero": (MOVE, RANGE),
    "RankOne": (COPY, CLEAR),
    "Unrelated": (THROW,),
}


def check_clear_fault(frame, owner):
    require(frame.outcome == "unwind" and frame.row[1] == owner and frame.row[4].startswith("0A") and
            frame.row[5:] == (CORE, RANGE, "System.Array::Clear"), "wrong clear failure identity")
    events = list(frame.events())[1:-1]
    require(all(e.row[1] == CORE and e.row[5] == CORE for e in events), "foreign helper")
    require(not any(e.row[6] in {"06008143", "06001EB7", "06001EAC", "0600035E"} for e in events),
            "data operation before matrix range failure")
    helper, ctor = "06002449", "060015B8"
    start = next((i for i, e in enumerate(events) if e.row[6] == helper), len(events))
    failure = events[start:]
    require(not any(e.event == "throw" for e in events[:start]) and
            all(e.row[4] == ("00000000" if e.event == "throw" else e.row[6]) for e in failure),
            "unexpected matrix fault operand")
    path = [(e.row[2], e.row[3], e.row[6], e.event) for e in failure if e.event != "return"]
    require(path == [
        (RANGE, "IL_0064", helper, "enter"),
        (helper, "IL_0000", ctor, "enter"),
        (ctor, "IL_0001", "06001FB8", "enter"),
        ("06001FB8", "IL_0005", "06001F56", "service"),
        (ctor, "IL_0006", "0600243E", "enter"),
        ("0600243E", "IL_0002", "060005AB", "enter"),
        ("060005AB", "IL_0001", "060005AA", "enter"),
        ("060005AA", "IL_000C", "060006ED", "enter"),
        ("0600243E", "IL_000D", "060005BC", "enter"),
        (ctor, "IL_0011", "060005BC", "enter"),
        (helper, "IL_0005", helper, "throw"),
        (RANGE, "IL_0064", helper, "unwind"),
    ], "wrong matrix range exception origin or constructor sequence")
    require(failure[-3].event == "return" and failure[-3].row == failure[1].row,
            "matrix range constructor did not return")


def check_clear(frame, owner):
    if frame.outcome == "unwind":
        check_clear_fault(frame, owner)
    else:
        check_transfer(frame, owner)
    events = list(frame.events())[1:-1]
    entered = Counter(e.row[6] for e in events if e.event == "enter")
    if frame.row[6] == RANGE:
        require(entered["06008149"] == entered["0600814A"] == 1, "missing array shape queries")
        header = [(e.row[3], e.row[4]) for e in events if e.row[2] == RANGE and e.event == "service"]
        require(header[2:5] == [("IL_002F", "2B000036"), ("IL_0036", "2B000037"),
                                ("IL_0042", "2B000038")], "wrong matrix bounds or payload displacement")
    else:
        require(frame.row[6] == CLEAR and entered["06007BAA"] == 1, "missing matrix data reference")


def check_copy(frame, owner):
    row = frame.row
    name = row[0]
    partial = name == "Entry::Partial"
    unrelated = name == "Entry::Unrelated"
    cross_type = partial or unrelated or name == "Entry::Widen"
    expected = COPY if unrelated or name in {"Entry::Prefix", "Entry::RankOne"} else MOVE
    require(row[1] == owner and row[4].startswith("0A") and
            row[5:] == (CORE, expected, "System.Array::Copy"), "wrong copy identity")
    require(frame.outcome == ("unwind" if partial or unrelated else "return"), "wrong copy outcome")
    events = list(frame.events())[1:-1]
    require(all(e.row[1] == CORE and e.row[5] == CORE for e in events), "foreign copy helper")
    entered = Counter(e.row[6] for e in events if e.event == "enter")
    bounds = 4 if expected == COPY else 2
    require(entered["06000280"] == 1, "missing CopyImpl")
    require(entered["0600028C"] == entered["06008117"] == bounds, "missing matrix bounds")
    require(entered["06008149"] == int(not cross_type) and
            entered["0600814A"] == bounds + 2 * cross_type, "wrong matrix identity or rank")
    require(entered["06000265"] == int(cross_type), "wrong array assignability check")
    require(not (entered["06001EAB"] or entered["06001EAC"]), "raw write to reference slots")
    barriers = [e.row[6] for e in events if e.event == "service" and e.row[6] in {"06000360", "06003EAC"}]
    throws = [(e.row[2], e.row[3]) for e in events if e.event == "throw"]
    if partial or unrelated:
        require(not barriers and not entered["0600036C"] and entered["06000281"] == 1,
                "failure used a bulk write")
        casts = [e.event for e in events if e.row[6] == "06008096"]
        require(entered["06000284"] == int(partial), "wrong per-element cast path")
        require(casts == (["enter", "return"] * 2 + ["enter", "unwind"] if partial else []),
                "incorrect successful prefix")
        require(throws == [("0600808E", "IL_0008") if partial else ("06000281", "IL_000F")],
                "wrong reference copy exception origin")
    else:
        batch = name == "Entry::Overlap"
        require(not throws and not entered["06000281"] and entered["0600036C"] == 1 and
                entered["0600036D"] == int(batch), "wrong bulk transfer path")
        require(barriers == ["06000360", "06003EAC"] * (2 if batch else 1), "wrong barrier or poll order")


def replay(args, caller, rows):
    fx = [args.runtime / name for name in IMAGES]
    require(all(digest(path) == IMAGES[path.name] for path in fx), "unexpected framework")
    owner = digest(caller)
    require(tuple(rows) == tuple(ROOTS), "missing reference matrix cases")
    for name, values in rows.items():
        require(values == [x ^ 47 for x in INPUTS], "reference matrix assertion failed for " + name)
    rejected(args.hosts, fx[:1], args.out, caller, "without-core", rows, 5)
    if args.baseline:
        rejected(args.baseline, fx, args.out, caller, "before", rows, 5)
    expected = [("Entry::" + name, call) for name, calls in ROOTS.items() for _ in INPUTS for call in calls]
    for group, images in (("forward", fx), ("reverse", fx[::-1])):
        trace, frames = run(args.hosts, images, args.out, caller, group, rows)
        dimensions = [("Entry::Overlap", LENGTH) for _ in INPUTS for _ in range(2)]
        check_dimensions(owner, trace, frames, dimensions)
        frames = [f for f in frames if f.row[6] != LENGTH]
        # Only the three existing preflight failures in Errors are outside the graph.
        preflight = native(trace)
        require(len(preflight) == 3 and all(name == "Entry::Errors" and service == "10024" and count == len(INPUTS)
                                            for (name, _, _, service), count in preflight.items()),
                "unexpected unlinked transfer")
        require([(frame.row[0], THROW if frame.outcome == "unwind" else frame.row[6])
                 for frame in frames] == expected, "wrong matrix call sequence")
        for frame in frames:
            if frame.row[6] in {COPY, MOVE}:
                check_copy(frame, owner)
            else:
                check_clear(frame, owner)
        print(group, len(rows) * len(INPUTS), "rows", len(frames), "original transfers",
              sum(frame.outcome == "unwind" for frame in frames), "expected exceptions")


def verify(args):
    args.out.mkdir(parents=True)
    names = tuple(ROOTS)
    source = program(args.source, "ReferenceTransferCases", names)
    caller, rows = reference(args.out, "ReferenceTransfer", source, names)
    replay(args, caller, rows)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path,
                        default=Path(__file__).with_name("ReferenceTransferCases.cs.in"))
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    verify(parser.parse_args())
