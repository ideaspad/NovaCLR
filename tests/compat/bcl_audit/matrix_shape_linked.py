"""Check actual System.Array dimension calls and object matrices on .NET 10.0.14 x64.

Use --runtime FX --hosts HOSTS --out NEW. Supply --source for a separate C# fixture.
"""

import argparse
from collections import Counter
from pathlib import Path

from class_array_linked import rejected
from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import LinkedFrame
from list_add_linked import reference, run
from migration import require
from value_array_linked import CLEAR, COPY, MOVE, RANGE, native, program


RANK = "0600026B"
LENGTH = "06000268"
LONG = "0600026A"
GET = "0600028A"
WIDE = "0600029E"
UPPER = "0600028B"
LOWER = "0600028C"
QUERIES = {
    RANK: "get_Rank", LENGTH: "get_Length", LONG: "get_LongLength",
    GET: "GetLength", WIDE: "GetLongLength", LOWER: "GetLowerBound", UPPER: "GetUpperBound",
}
THROWS = {GET: "IL_0022", LOWER: "IL_001D", UPPER: "IL_0024"}
SHAPE = (RANK, LENGTH, GET, LOWER, UPPER)
# A leading ! marks an exceptional return to the caller, including a nested
# GetLength exception propagated through GetLongLength.
ROOTS = {
    "Bounds": (RANK, LENGTH, GET, LOWER, LOWER, UPPER, UPPER, UPPER),
    "Typed": (LOWER, UPPER),
    "Address": (),
    "Covariance": (),
    "IndexOrder": ("!" + LOWER, "!" + UPPER),
    "Edges": (UPPER, LENGTH, UPPER, LOWER),
    "Transfer": (),
    "CastCopy": (),
    "RankOne": (RANK, LONG, GET, WIDE, LOWER, UPPER),
    "RankLimit": (RANK, LOWER, UPPER, WIDE, GET, "!" + GET, "!" + WIDE, UPPER),
    "WideIndices": (),
    "Interior": (),
}


def check_query(frame, owner):
    row = frame.row
    token = row[6]
    failed = frame.outcome == "unwind"
    require(row[1] == owner and row[4].startswith("0A") and row[5] == CORE and
            row[7] == "System.Array::" + QUERIES[token], "wrong dimension identity")
    events = list(frame.events())[1:-1]
    require(all(e.row[1] == CORE and e.row[5] == CORE for e in events), "foreign dimension dependency")
    entered = Counter(e.row[6] for e in events if e.event == "enter")
    service = Counter(e.row[6] for e in events if e.event == "service")
    throws = [(e.row[2], e.row[3]) for e in events if e.event == "throw"]
    if token in {LENGTH, LONG}:
        require(not failed and not throws and entered["06000269"] == int(token == LONG),
                "wrong length getter or failure")
        require([e.row[4] for e in events if e.event == "service"] == ["2B00002D"],
                "unverified array length projection")
        return
    require(entered["06008118"] == entered["0600814A"] == service["0600811B"] == 1,
            "missing managed rank computation")
    require(entered[GET] == int(token == WIDE), "missing GetLongLength child")
    inner = GET if token == WIDE else token
    header = not failed and token != RANK
    require(entered["06008117"] == int(header), "unexpected matrix bounds helper")
    require(service["06008363"] == (2 if token == UPPER else 1) * int(header),
            "wrong number of header offsets")
    require(entered["06002217"] == service["06001F56"] == entered["060015B9"] == int(failed) and
            not service["060015B9"] and not entered["06001FB8"], "incorrect array dimension exception path")
    constructors = [e.row[6] for e in events if e.event == "enter" and
                    (e.row[7].endswith("::.ctor") or e.row[6] == "060005BC")]
    chain = ["060015B9", "0600243E", "060005AB", "060005AA", "060006ED", "060005BC", "060005BC"]
    require(constructors == (chain if failed else []), "wrong dimension constructor or HResult sequence")
    require(throws == ([(inner, THROWS[inner])] if failed else []), "wrong array dimension throw site")


def check_dimensions(owner, trace, frames, expected):
    queries = [f for f in frames if isinstance(f, LinkedFrame) and f.row[6] in QUERIES]
    observed = [(f.row[0], ("!" if f.outcome == "unwind" else "") + f.row[6]) for f in queries]
    require(observed == expected, "unexpected matrix dimension call sequence")
    for frame in queries:
        check_query(frame, owner)
    # Pair each original call with the precise MemberRef and return or unwind.
    # A vector may legitimately use the same caller site via the scalar path.
    indices = [i for i, row in enumerate(trace) if row[2] in {"20000", "20001"} and row[3] in QUERIES]
    require(len(indices) == len(queries), "extra or missing dimension dispatch")
    for index, frame in zip(indices, queries, strict=True):
        entry, _, caller, site, operand, _, token, name = frame.row
        outcome = "20001" if frame.outcome == "unwind" else "20000"
        require(index > 0 and trace[index - 1][1:] == [site, "6F", operand, entry, caller] and
                trace[index] == [name, site, outcome, token, entry, caller], "dimension dispatch mismatch")
    return queries


def replay(args, caller, rows):
    fx = [args.runtime / name for name in IMAGES]
    require(all(digest(path) == IMAGES[path.name] for path in fx), "unexpected framework")
    require(tuple(rows) == tuple(ROOTS), "incomplete object matrix cases")
    for name, values in rows.items():
        require(values == [x ^ 23 for x in INPUTS], "oracle assertion failed for " + name)
    blocked = {name: rows[name] for name in ROOTS if ROOTS[name] or name in {"Transfer", "CastCopy"}}
    rejected(args.hosts, fx[:1], args.out, caller, "without-core", blocked, 5)
    expected = [("Entry::" + name, token) for name, tokens in ROOTS.items() for _ in INPUTS for token in tokens]
    transfers = [("Entry::" + name, token) for name, tokens in (
        ("Transfer", (MOVE, CLEAR, RANGE)), ("CastCopy", (COPY, CLEAR, "!" + COPY, CLEAR)))
        for _ in INPUTS for token in tokens]
    owner = digest(caller)
    for label, images in (("forward", fx), ("reverse", fx[::-1])):
        trace, frames = run(args.hosts, images, args.out, caller, label, rows)
        check_dimensions(owner, trace, frames, expected)
        moved = [f for f in frames if f.row[6] in {MOVE, CLEAR, RANGE, COPY}]
        require(not native(trace) and all(f.row[1] == owner and f.row[5] == CORE for f in moved),
                "unlinked array transfer")
        require([(f.row[0], ("!" if f.outcome == "unwind" else "") + f.row[6]) for f in moved] == transfers,
                "wrong matrix transfer or exception")
        require(not any(row[2] == "10056" and int(row[3], 16) in {0, 1, 2, 8, 9, 10, 11} for row in trace),
                "legacy matrix dimension handler")
        print(label, len(expected), "dimension calls", len(moved), "transfers")


def verify(args):
    args.out.mkdir(parents=True)
    names = tuple(ROOTS)
    source = program(args.source, "MatrixShapeCases", names)
    caller, rows = reference(args.out, "MatrixShape", source, names)
    replay(args, caller, rows)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("MatrixShapeCases.cs.in"))
    for option in ("runtime", "hosts", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    verify(parser.parse_args())
