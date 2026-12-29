"""Audit dimensional queries on rectangular value arrays using .NET 10.0.14 x64.

Use --hosts HOSTS --runtime FRAMEWORK --out NEW. An optional --baseline
points to the two hosts before value arrays joined the dimension graph.
"""

import argparse
from collections import Counter
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from list_add_linked import reference, run
from matrix_shape_linked import GET, LENGTH, LONG, LOWER, RANK, UPPER, WIDE, check_dimensions
from migration import require
from value_array_linked import program


ROOTS = {
    "Shape": (RANK, LENGTH, LONG, GET, WIDE, LOWER, UPPER),
    "Erased": (RANK, LENGTH, GET, UPPER, LOWER),
    "Empty": (LENGTH, LONG, GET, UPPER, LOWER, WIDE),
    "Shared": (GET, GET, GET, "!" + GET, GET, GET),
    "RankLimit": (RANK, LENGTH, GET, LOWER, UPPER, "!" + WIDE),
    "Faults": ("!" + GET, "!" + WIDE, "!" + LOWER, "!" + UPPER, GET),
    "IndexOrder": (GET, UPPER, "!" + GET),
    "StoreOrder": (GET, UPPER, UPPER),
    "Interior": (LOWER, UPPER, "!" + GET, WIDE),
}
# ArrayOp used by the established ArrayExtension route.
NATIVE = {LENGTH: 0, LONG: 1, RANK: 2, GET: 8, WIDE: 9, LOWER: 10, UPPER: 11}


def dimensions(trace):
    return Counter((row[4], int(row[3], 16)) for row in trace if row[2] == "10056"
                   and int(row[3], 16) in NATIVE.values())


def replay(args, caller, rows):
    images = [args.runtime / name for name in IMAGES]
    require(all(digest(path) == IMAGES[path.name] for path in images), "unexpected framework")
    require(tuple(rows) == tuple(ROOTS), "incomplete value matrix cases")
    for name, values in rows.items():
        require(values == [x ^ 23 for x in INPUTS], "reference assertion failed in " + name)
    owner = digest(caller)
    expected = [("Entry::" + name, token) for name, tokens in ROOTS.items() for _ in INPUTS for token in tokens]
    # Only the two int[,] calls through Extent already entered the graph.
    previous = [("Entry::Shared", GET)] * (2 * len(INPUTS))
    if args.baseline:
        trace, frames = run(args.baseline, images, args.out, caller, "before", rows)
        check_dimensions(owner, trace, frames, previous)
        native = Counter((name, NATIVE[token.lstrip("!")]) for name, token in expected)
        native.subtract((name, NATIVE[token]) for name, token in previous)
        require(dimensions(trace) == native, "wrong value matrix baseline")
        print("before", len(previous), "linked queries,", sum(native.values()), "native queries")
    for group, order in (("forward", images), ("reverse", images[::-1])):
        trace, frames = run(args.hosts, order, args.out, caller, group, rows)
        queries = check_dimensions(owner, trace, frames, expected)
        require(not dimensions(trace), "dimension call also took the native route")
        shared = [frame.row[2:5] for frame in queries if frame.row[0] == "Entry::Shared"]
        require(len(set(shared)) == 1, "expected one shared dimension site")
        failures = sum(frame.outcome == "unwind" for frame in queries)
        print(group, len(queries), "linked queries,", failures, "dimension failures with original constructors")


def verify(args):
    args.out.mkdir(parents=True)
    source = program(args.source, "StructMatrixShapeCases", tuple(ROOTS))
    caller, rows = reference(args.out, "StructMatrixShape", source, tuple(ROOTS))
    replay(args, caller, rows)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("StructMatrixShapeCases.cs.in"))
    parser.add_argument("--baseline", type=Path)
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    verify(parser.parse_args())
