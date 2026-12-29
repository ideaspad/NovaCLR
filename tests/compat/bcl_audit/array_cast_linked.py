"""Trace CopyImpl on local reference arrays using the Windows x64 10.0.14 images.

Run with --source ArrayCastCases.cs --hosts HOSTS --runtime FRAMEWORK --out NEW.
Optional --baseline HOSTS uses the pair before reference cast support.
"""
import argparse
from collections import Counter
from pathlib import Path

from array_box_linked import BOX, UNBOX, box_frame

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from list_add_linked import reference, run
from migration import require
from value_array_linked import COPY, MOVE, CLEAR, native, program


CONSTRAINED = "0600027D"
STRING_LENGTH = "060009E2"
IMPL, SLOW, EACH = "06000280", "06000281", "06000284"
CHECK, CAST, INSTANCE = "06008096", "06008177", "060080AE"
BULK, MISMATCH = "0600036C", "06000CFD"
# The number of checked slots includes the one whose cast fails.
ROOTS = {
    "Downcast": ((COPY, 5), (CLEAR, 0)),
    "Partial": ((MOVE, -4),),
    "StringFailure": ((COPY, -1),),
    "Upcast": ((MOVE, "bulk"), (CLEAR, 0)),
    "Atomic": ((CONSTRAINED, "reject"),) * 3,
    "Reliable": ((CONSTRAINED, "same"), (CONSTRAINED, "bulk"), (CLEAR, 0)),
    "Contracts": ((COPY, "bulk"), (COPY, -3)),
    "Disjoint": ((COPY, "reject"), (MOVE, "reject"), (CONSTRAINED, "reject")),
    "Ranges": ((MOVE, 0),),
    "Messages": ((COPY, "reject"), (STRING_LENGTH, 0), (CONSTRAINED, "reject"), (STRING_LENGTH, 0)),
    "Interfaces": ((COPY, -3), (CLEAR, 0)),
}


def copy_frame(frame, owner, expected):
    row = frame.row
    root = row[6]
    require(root in (CONSTRAINED, COPY, MOVE) and row[1] == owner and row[4].startswith("0A") and
            row[5] == CORE and row[7] == "System.Array::" +
            ("ConstrainedCopy" if root == CONSTRAINED else "Copy"), "wrong reference copy root")
    events = list(frame.events())[1:-1]
    require(all(e.row[1] == CORE and e.row[5] == CORE for e in events), "unverified reference copy edge")
    entered = Counter(e.row[6] for e in events if e.event == "enter")
    services = Counter(e.row[6] for e in events if e.event == "service")
    require(entered[IMPL] == 1 and entered["06000265"] == int(expected != "same"), "wrong type check")
    require(not any(entered[k] for k in ("06000282", "06000283", "06000285", "06001EAB")),
            "unexpected boxing, widening or raw move")
    bulk = expected in ("same", "bulk")
    require(entered[BULK] == int(bulk) and entered[SLOW] == int(not bulk and root != CONSTRAINED),
            "wrong copy branch")
    require(bool(services[CAST]) == (expected != "same"), "missing type cast import")
    count = abs(expected) if isinstance(expected, int) else 0
    require(entered[EACH] == int(count > 0) and entered[CHECK] == count, "wrong per-slot check count")
    require(services[MISMATCH] == int(expected == "reject"), "wrong mismatch constructor")
    failing = isinstance(expected, int) and expected < 0
    require(frame.outcome == ("unwind" if failing or expected == "reject" else "return"), "wrong result")
    if failing:
        expected_imports = 2 if row[0] == "Entry::Interfaces" else 1
        require(services[INSTANCE] == expected_imports and
                any(e.event == "unwind" and e.row[6] == CHECK for e in events),
                "failed cast did not unwind the original checker")
        at = max(i for i, e in enumerate(events) if e.row[6] == INSTANCE)
        require([(e.event, e.row[2], e.row[3], e.row[4], e.row[6]) for e in events[at:at + 2]] == [
            ("service", "0600808E", "IL_0008", INSTANCE, INSTANCE),
            ("throw", "0600808E", "IL_0008", "00000000", "0600808E")
        ], "cast failure at the wrong call instruction")
    if expected == "reject":
        throws = [(e.row[2], e.row[3]) for e in events if e.event == "throw"]
        require(throws == ([(IMPL, "IL_0144")] if root == CONSTRAINED else [(SLOW, "IL_000F")]),
                "wrong reliable or ordinary throw site")


def blocked(hosts, images, out, caller, group, rows, status):
    values, _, frames = capture(hosts, images, out, caller, group, tuple(rows), rows)
    require(not frames, "unexpected partially linked operation")
    for method, expected in rows.items():
        for x, want in zip(INPUTS, expected, strict=True):
            sentinel = 2147483647 if want == -2147483648 else -2147483648
            require(values[method, x] == (sentinel, status), f"{group} {method} {x} {values[method, x]}")


def verify(args):
    args.out.mkdir(parents=True)
    fx = [args.runtime / name for name in IMAGES]
    require(all(digest(path) == IMAGES[path.name] for path in fx), "unexpected framework images")
    names = (*ROOTS, "Boxing", "Unboxing")
    source = program(args.source, "ArrayCastCases", names)
    caller, rows = reference(args.out, "ArrayCast", source, names)
    mixed = {name: rows.pop(name) for name in ("Boxing", "Unboxing")}
    owner = digest(caller)
    blocked(args.hosts, fx[:1], args.out, caller, "mixed-without-core", mixed, 5)
    unsupported = {name: rows[name] for name in ("Downcast", "Partial", "StringFailure", "Upcast", "Contracts")}
    blocked(args.hosts, fx[:1], args.out, caller, "without-core", unsupported, 5)
    if args.baseline:
        blocked(args.baseline, fx, args.out, caller, "before", unsupported, 5)
        blocked(args.baseline, fx, args.out, caller, "before-reliable",
                {k: rows[k] for k in ("Atomic", "Reliable")}, 3)
    expected = [("Entry::" + name, token, result) for name, calls in ROOTS.items()
                for _ in INPUTS for token, result in calls]
    for group, images in (("forward", fx), ("reverse", fx[::-1])):
        scalar_trace, scalar_frames = run(args.hosts, images, args.out, caller, group + "-mixed", mixed)
        require(not native(scalar_trace), "unexpected mixed transfer replay")
        for frame, name in zip(scalar_frames, (n for n in mixed for _ in INPUTS), strict=True):
            require(frame.row[0] == "Entry::" + name and frame.row[6] == COPY, "wrong scalar transfer")
            box_frame(frame, owner, BOX if name == "Boxing" else UNBOX, 1)
        trace, frames = run(args.hosts, images, args.out, caller, group, rows)
        for frame, (name, token, result) in zip(frames, expected, strict=True):
            require((frame.row[0], frame.row[6]) == (name, token), "wrong array root order")
            if token == STRING_LENGTH:
                require(frame.row[5] == CORE and frame.row[7] == "System.String::get_Length" and
                        frame.outcome == "return", "bad message length read")
            elif token != CLEAR:
                copy_frame(frame, owner, result)
        handlers = native(trace)
        require(sum(handlers.values()) == len(INPUTS) and
                all(row[0] == "Entry::Ranges" for row in handlers), "native transfer replay")
    print("PASS per-element casts, partial writes, reliable rejection, barriers, GC and original throw sites")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("ArrayCastCases.cs.in"))
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    verify(parser.parse_args())
