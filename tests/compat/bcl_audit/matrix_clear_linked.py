"""Audit original Clear IL for x64 .NET 10.0.14 matrices with and without references.

Use --runtime FRAMEWORK --hosts HOSTS --out NEW. The optional --baseline
takes the hosts before rectangular structs joined the transfer graph.
"""

import argparse
from collections import Counter
from pathlib import Path

from decimal_cases import IMAGES, INPUTS, digest
from list_add_linked import reference, run
from matrix_transfer_linked import check_clear
from migration import require
from numeric_matrix_linked import check_transfer
from value_array_linked import CLEAR, RANGE, native, program


# Distinguish signed guard failures from upper endpoint failures. Only
# the latter should enter Array.get_NativeLength before the throw helper.
RAW = (RANGE, "raw")
ALL_RAW = (CLEAR, "raw")
REFS = (RANGE, "refs")
ALL_REFS = (CLEAR, "refs")
SIGNED = (RANGE, "signed")
EXTENT = (RANGE, "extent")
ROOTS = {
    "Plain": (RAW, ALL_RAW),
    "Tracked": (REFS, ALL_REFS),
    "Interior": (REFS, REFS),
    "Shared": (REFS, RAW, REFS),
    "Edges": (SIGNED, SIGNED, EXTENT, EXTENT, REFS, REFS),
    "Empty": (ALL_RAW, RAW, ALL_REFS, REFS, EXTENT, EXTENT),
    "Lower": (REFS, SIGNED, REFS),
    "Wrap": (SIGNED, SIGNED, RAW),
}


def clears(frames):
    return [frame for frame in frames if frame.row[7] == "System.Array::Clear"]


def replay(args, caller, rows):
    images = [args.runtime / name for name in IMAGES]
    require(all(digest(path) == IMAGES[path.name] for path in images), "framework image mismatch")
    require(tuple(rows) == tuple(ROOTS), "incomplete matrix clear cases")
    for name, values in rows.items():
        require(values == [x ^ 23 for x in INPUTS], "reference assertion failed in " + name)
    expected = [(name, token, route) for name, calls in ROOTS.items() for _ in INPUTS for token, route in calls]
    if args.baseline:
        trace, frames = run(args.baseline, images, args.out, caller, "before", rows)
        linked = {"Lower", "Wrap"}
        old = [("Entry::" + name, token) for name, token, _ in expected if name in linked]
        require([(f.row[0], f.row[6]) for f in clears(frames)] == old, "wrong matrix clear baseline")
        actual = Counter()
        for (name, _, _, service), count in native(trace).items():
            require(service == "10025", "unexpected copy in clear baseline")
            actual[name] += count
        require(actual == Counter("Entry::" + name for name, _, _ in expected if name not in linked),
                "wrong previous clear dispatch")
        print("before", len(old), "linked clears,", sum(actual.values()), "native clears")
    owner = digest(caller)
    for group, order in (("forward", images), ("reverse", images[::-1])):
        trace, frames = run(args.hosts, order, args.out, caller, group, rows)
        selected = clears(frames)
        require(len(selected) == len(expected) and not native(trace), "wrong matrix Clear dispatch")
        sites = set()
        routes = Counter()
        for frame, (name, token, route) in zip(selected, expected, strict=True):
            require(frame.row[0] == "Entry::" + name and frame.row[6] == token, "wrong matrix overload")
            if name == "Shared":
                sites.add(frame.row[2:5])
            if route == "raw":
                check_transfer(frame, owner, name, token, None)
            else:
                require(frame.outcome == ("return" if route == "refs" else "unwind"), "wrong clear result")
                check_clear(frame, owner)
            lengths = sum(e.event == "enter" and e.row[6] == "06000269" for e in frame.events())
            require(lengths == int(route != "signed"), "wrong order of signed and length checks")
            routes[route] += 1
        require(len(sites) == 1, "the two element layouts must share one C# call site")
        print(group, len(selected), "original matrix clears", dict(routes))


def verify(args):
    args.out.mkdir(parents=True)
    source = program(args.source, "MatrixClearCases", tuple(ROOTS))
    caller, rows = reference(args.out, "MatrixClear", source, tuple(ROOTS))
    replay(args, caller, rows)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("MatrixClearCases.cs.in"))
    parser.add_argument("--baseline", type=Path)
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    verify(parser.parse_args())
