"""Verify boxed value and object[] transfers on the Windows x64 .NET 10.0.14 images.

Use --source ArrayBoxCases.cs --runtime FRAMEWORK --hosts HOSTS --out NEW.
Optional --baseline HOSTS compares against the reference-only copy graph.
"""
import argparse
from collections import Counter
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from list_add_linked import reference, run
from migration import require
from value_array_linked import COPY, MOVE, program


CONSTRAINED, LENGTH = "0600027D", "060009E2"
IMPL, SLOW, UNBOX, BOX = "06000280", "06000281", "06000282", "06000283"
HELPER, CAST, ALLOCATE = "0600811A", "060080A5", "06000718"
ALLOC, WIDTH, MOVE_BYTES = "0600071A", "06008158", "06001EAB"
# Each count includes only successfully transferred payloads.
ROOTS = {
    "RoundTrip": ((COPY, BOX, 5), (COPY, UNBOX, 5)),
    "Offsets": ((MOVE, BOX, 3), (MOVE, UNBOX, 3)),
    "Null": ((MOVE, "invalid", 2), (LENGTH, "", 0)),
    "WrongClass": ((MOVE, "invalid", 1), (LENGTH, "", 0)),
    "WrongString": ((MOVE, "invalid", 0), (LENGTH, "", 0)),
    "WrongBox": ((MOVE, "invalid", 3), (LENGTH, "", 0)),
    "Reliable": ((CONSTRAINED, "reject", 0),) * 5,
    "Disjoint": ((COPY, "reject", 0),) * 2 + ((MOVE, "reject", 0),) * 2,
    "Empty": ((MOVE, "empty", 0), (COPY, "empty", 0)),
    "Bounds": (),
    "OtherValue": ((COPY, BOX, 1),),
}


def box_frame(frame, owner, branch, count, *, tracked=False):
    row = frame.row
    root = row[6]
    require(row[1] == owner and row[4].startswith("0A") and row[5] == CORE and root in (COPY, MOVE, CONSTRAINED)
            and row[7] == ("System.Array::ConstrainedCopy" if root == CONSTRAINED else "System.Array::Copy"),
            "bad mixed copy root")
    events = list(frame.events())[1:-1]
    require(all(e.row[1] == CORE and e.row[5] == CORE for e in events), "unexpected dependency")
    entered = Counter(e.row[6] for e in events if e.event == "enter")
    services = Counter(e.row[6] for e in events if e.event == "service")
    require(entered[IMPL] == 1 and entered["06000265"] == 1 and
            entered[SLOW] == int(root != CONSTRAINED), "missing CopyImpl assignment guard")
    require(entered[BOX] == int(branch == BOX) and entered[UNBOX] == int(branch in (UNBOX, "invalid")),
            "wrong transfer loop")
    require(not any(entered[t] for t in ("06000284", "06000285")), "unexpected widening or cast loop")
    n = count if branch == BOX else 0
    require(entered[HELPER] == entered[CAST] == entered[ALLOCATE] == services[ALLOC] == n and
            services[WIDTH] == (0 if tracked else n) and entered["0600815D"] == (n if tracked else 0),
            "incorrect box allocation or payload size")
    bulk = "0600036C"
    transfer = bulk if tracked else MOVE_BYTES
    box_site, unbox_site = ("IL_0024", "IL_0083") if tracked else ("IL_0039", "IL_0093")
    require(entered[MOVE_BYTES if tracked else bulk] == 0 and entered[transfer] == count and
            [(e.row[2], e.row[3]) for e in events if e.event == "enter" and e.row[6] == transfer] ==
            ([(CAST, box_site)] if branch == BOX else [(UNBOX, unbox_site)]) * count, "wrong payload writes")
    barriers = [e.row[6] for e in events if e.event == "service" and e.row[6] in {"06000360", "06003EAC"}]
    require(barriers == ["06000360", "06003EAC"] * (count if tracked else 0), "wrong barrier store or poll")
    throws = [(e.row[2], e.row[3]) for e in events if e.event == "throw"]
    if branch == "invalid":
        require(throws == [(UNBOX, "IL_0071")] and services["060018C0"] == 1, "wrong unbox fault")
    elif branch == "reject":
        require(throws == ([(IMPL, "IL_0144")] if root == CONSTRAINED else [(SLOW, "IL_000F")]) and
                services["06000CFD"] == 1, "wrong type mismatch")
    else:
        require(not throws, "unexpected transfer exception")
    require(frame.outcome == ("unwind" if throws else "return"), "wrong transfer outcome")


def unavailable(hosts, fx, out, caller, group, rows):
    values, _, frames = capture(hosts, fx, out, caller, group, tuple(rows), rows)
    require(not frames, "partial execution before rejection")
    for name, expected in rows.items():
        for x, want in zip(INPUTS, expected, strict=True):
            sentinel = 2147483647 if want == -2147483648 else -2147483648
            require(values[name, x] == (sentinel, 5), f"{group} {name} {x} {values[name, x]}")


def verify(args):
    args.out.mkdir(parents=True)
    fx = [args.runtime / name for name in IMAGES]
    require(all(digest(path) == IMAGES[path.name] for path in fx), "incorrect framework images")
    names = tuple(ROOTS)
    caller, rows = reference(args.out, "ArrayBox", program(args.source, "ArrayBoxCases", names), names)
    owner = digest(caller)
    mixed = {name: rows[name] for name in ROOTS if name != "Bounds"}
    unavailable(args.hosts, fx[:1], args.out, caller, "without-core", mixed)
    if args.baseline:
        unavailable(args.baseline, fx, args.out, caller, "before", mixed)
    expected = [("Entry::" + name, token, branch, count) for name, calls in ROOTS.items()
                for _ in INPUTS for token, branch, count in calls]
    for group, images in (("forward", fx), ("reverse", fx[::-1])):
        trace, frames = run(args.hosts, images, args.out, caller, group, rows)
        for frame, (name, token, branch, count) in zip(frames, expected, strict=True):
            require((frame.row[0], frame.row[6]) == (name, token), "wrong array root order")
            if token == LENGTH:
                require(frame.row[5] == CORE and frame.row[7] == "System.String::get_Length" and
                        frame.outcome == "return", "wrong exception message observation")
            else:
                box_frame(frame, owner, branch, count)
        handlers = Counter((row[4], row[2]) for row in trace if row[2] == "10024" or
                           (row[2] == "10056" and row[3] == "00000011"))
        require(handlers == {("Entry::Bounds", kind): 2 * len(INPUTS) for kind in ("10024", "10056")},
                "native duplicate or changed validation route")
    print("PASS boxed payloads, partial unboxing, rejection before allocation and range order")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("ArrayBoxCases.cs.in"))
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    verify(parser.parse_args())
