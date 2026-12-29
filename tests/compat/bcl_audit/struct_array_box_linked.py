"""Check .NET 10.0.14 x64 mixed struct and object vector transfers.

Run python -B struct_array_box_linked.py --source StructArrayBoxCases.cs.in
--runtime FRAMEWORK --hosts HOSTS --out NEW [--baseline SCALAR_ONLY_HOSTS].
"""
import argparse
from pathlib import Path

from array_box_linked import BOX, CONSTRAINED, LENGTH, UNBOX, box_frame, unavailable
from decimal_cases import CORE, IMAGES, INPUTS, digest
from list_add_linked import reference, run
from migration import require
from value_array_linked import COPY, MOVE, native, program


EQUALS = "06000989"
ROOTS = {
    "Narrow": ((COPY, BOX, 2), (COPY, UNBOX, 2)),
    "PointerWidth": ((MOVE, BOX, 2), (MOVE, UNBOX, 2)),
    "Numeric": ((COPY, BOX, 2), (COPY, UNBOX, 2)),
    "References": ((MOVE, BOX, 2), (MOVE, UNBOX, 2), (EQUALS, "", 0)),
    "Direct": ((COPY, UNBOX, 2),),
    "SameShape": ((MOVE, "invalid", 1), (LENGTH, "", 0)),
    "Null": ((MOVE, "invalid", 2), (LENGTH, "", 0)),
    "WrongScalar": ((MOVE, "invalid", 0), (LENGTH, "", 0)),
    "Empty": ((MOVE, "empty", 0), (COPY, "empty", 0)),
    "Reliable": ((CONSTRAINED, "reject", 0),) * 3,
}


def verify(args):
    args.out.mkdir(parents=True)
    fx = [args.runtime / name for name in IMAGES]
    require(all(digest(path) == IMAGES[path.name] for path in fx), "incorrect framework images")
    names = tuple(ROOTS)
    source = program(args.source, "StructArrayBoxCases", names)
    caller, rows = reference(args.out, "StructArrayBox", source, names)
    owner = digest(caller)
    unavailable(args.hosts, fx[:1], args.out, caller, "without-core", rows)
    if args.baseline:
        unavailable(args.baseline, fx, args.out, caller, "before", rows)
    expected = [("Entry::" + name, token, branch, count) for name, calls in ROOTS.items()
                for _ in INPUTS for token, branch, count in calls]
    for group, images in (("forward", fx), ("reverse", fx[::-1])):
        trace, frames = run(args.hosts, images, args.out, caller, group, rows)
        require(not native(trace) and not any(r[2:4] == ["10056", "00000011"] for r in trace),
                "duplicate native array transfer")
        for frame, (name, token, branch, count) in zip(frames, expected, strict=True):
            require((frame.row[0], frame.row[6]) == (name, token), "wrong array root order")
            if token in (LENGTH, EQUALS):
                member = "get_Length" if token == LENGTH else "op_Equality"
                require(frame.row[1] == owner and frame.row[5] == CORE and frame.row[7] == "System.String::" + member
                        and frame.outcome == "return", "wrong managed result observation")
            else:
                box_frame(frame, owner, branch, count, tracked=name == "Entry::References")
    print("PASS mixed value arrays, exact box types, barriers, offsets and partial failures")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("StructArrayBoxCases.cs.in"))
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    verify(parser.parse_args())
