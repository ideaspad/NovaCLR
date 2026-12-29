"""Audit System.Array.CopyTo(Array, Int32/Int64) with non-zero lower bounds.

Use --source ClosedCopyBoundsCases.cs --runtime FX --hosts HOSTS --out NEW.
Optional --baseline HOSTS checks the preceding implementation on the same DLL.
"""
import argparse
from collections import Counter
from pathlib import Path

from array_cast_linked import BULK, CHECK, EACH, IMPL, MISMATCH, SLOW, blocked
from decimal_cases import CORE, IMAGES, INPUTS, digest
from list_add_linked import reference, run
from migration import require
from value_array_linked import MOVE, native, program


COPY_TO_I32 = "060002BA"
COPY_TO_I64 = "060002BB"
THROW_INDEX = "06002476"
THROW_RANK = "0600246F"
THROW_NULL = "06000C9D"
THROW_LESS = "06000CAC"
STRING_HELPERS = {
    ("060009E2", "System.String::get_Length"),
    ("06000989", "System.String::op_Equality"),
    ("0600098A", "System.String::op_Inequality"),
}

STEPS = {
    "Wide": ((COPY_TO_I64, "same"),),
    "Offsets": ((COPY_TO_I64, "impl_bulk"),),
    "FromBounds": ((COPY_TO_I32, 3),),
    "NullInt": ((COPY_TO_I32, "null"),),
    "NullLong": ((COPY_TO_I64, "null"),),
    "WidePriority": ((COPY_TO_I64, "wide"),),
    "RankPriority": ((COPY_TO_I32, "dest_rank"),),
    "Negative": ((COPY_TO_I64, "negative"),),
    "ShortRecover": ((COPY_TO_I64, "size"), (COPY_TO_I64, "same")),
    "WideRank": ((COPY_TO_I64, "wide"),),
    "WidePartial": ((COPY_TO_I64, -3),),
    "LowLimit": ((COPY_TO_I64, "impl_bulk"),),
    "HighLimit": ((COPY_TO_I64, "size"),),
    "RankSource": ((COPY_TO_I64, "src_rank"),),
    "RoundTrip": ((COPY_TO_I32, "impl_bulk"), (COPY_TO_I64, "impl_bulk"), (COPY_TO_I64, 3)),
    "ShortBound": ((COPY_TO_I32, "size"),),
    "LimitsRecover": ((COPY_TO_I64, "wide"), (COPY_TO_I64, "wide"), (COPY_TO_I64, "same")),
    "VectorNegative": ((COPY_TO_I32, "negative"),),
    "Empty": ((COPY_TO_I64, "impl_bulk"),),
    "PartialBounds": ((COPY_TO_I64, -3), (COPY_TO_I32, 3)),
    "NullSourceBounds": ((COPY_TO_I32, "null"),),
    "TypedBounds": ((COPY_TO_I64, "impl_bulk"), (COPY_TO_I32, "impl_bulk"), (COPY_TO_I64, 4)),
    "DisjointBounds": ((COPY_TO_I64, "reject"), (COPY_TO_I32, "impl_bulk")),
}


def check_copy_to_i32(frame, expected):
    children = [(item.row[2], item.row[3], item.row[4], item.row[6]) for item in frame.children]
    if expected == "dest_rank":
        calls = [("IL_0004", "0600026B"), ("IL_000E", THROW_RANK)]
    elif expected == "null":
        calls = [("IL_0016", "0600028C"), ("IL_001E", "06000268"), ("IL_0023", MOVE)]
    else:
        calls = [("IL_0004", "0600026B"), ("IL_0016", "0600028C"), ("IL_001E", "06000268"), ("IL_0023", MOVE)]
    require(children == [(COPY_TO_I32, il, token, token) for il, token in calls],
            f"wrong CopyTo(Array, Int32) calls for {frame.row[0]} {expected}: {children}")

    events = list(frame.events())[1:-1]
    require(all(e.row[1] == CORE and e.row[5] == CORE for e in events), "foreign CopyTo edge")
    entered = Counter(e.row[6] for e in events if e.event == "enter")
    services = Counter(e.row[6] for e in events if e.event == "service")
    failures = [(e.row[2], e.row[3]) for e in events if e.event == "throw"]
    checked = abs(expected) if isinstance(expected, int) else 0
    failed = expected in ("null", "dest_rank", "negative", "size", "src_rank", "reject") or (
        isinstance(expected, int) and expected < 0
    )
    require(frame.outcome == frame.children[-1].outcome == ("unwind" if failed else "return"),
            f"unexpected CopyTo outcome for {frame.row[0]} {expected}")
    require(entered[IMPL] == int(expected not in ("same", "dest_rank")),
            f"unexpected CopyImpl count for {frame.row[0]} {expected}: {entered[IMPL]}")
    require(entered[BULK] == int(expected in ("same", "impl_bulk")),
            f"unexpected bulk transfer for {frame.row[0]} {expected}: {entered[BULK]}")
    require(entered[SLOW] == int(expected == "reject" or checked > 0) and
            entered[EACH] == int(checked > 0) and entered[CHECK] == checked,
            f"wrong cast progress for {frame.row[0]} {expected}")
    require(services[MISMATCH] == int(expected == "reject"),
            f"wrong mismatch exception for {frame.row[0]} {expected}")

    throw_sites = {
        "dest_rank": (THROW_RANK, "IL_0006"),
        "null": (THROW_NULL, "IL_0006"),
        "negative": (THROW_LESS, "IL_0023"),
        "size": (IMPL, "IL_00C1"),
        "src_rank": (IMPL, "IL_0041"),
        "reject": (SLOW, "IL_000F"),
    }
    if failed:
        failure = ("0600808E", "IL_0008") if checked else throw_sites[expected]
        require(failures == [failure], f"unexpected throw site for {frame.row[0]} {expected}: {failures}")
    else:
        require(not failures, f"unexpected throw for {frame.row[0]} {expected}: {failures}")

    if expected == "dest_rank":
        require(any(e.event == "enter" and e.row[7] == "System.ArgumentException::.ctor" for e in events),
                "missing rank ArgumentException ctor")
    elif expected == "null":
        require(any(e.event == "enter" and e.row[7] == "System.ArgumentNullException::.ctor" for e in events),
                "missing ArgumentNullException ctor")
    elif expected == "negative":
        require(any(e.event == "enter" and e.row[7] == "System.ArgumentOutOfRangeException::.ctor" for e in events),
                "missing ArgumentOutOfRangeException ctor")
    elif expected == "size":
        require(any(e.event == "enter" and e.row[7] == "System.ArgumentException::.ctor" for e in events),
                "missing destination size ArgumentException ctor")
    elif expected == "src_rank":
        require(any(e.event == "enter" and e.row[7] == "System.RankException::.ctor" for e in events),
                "missing RankException ctor")


def check_root(frame, owner, token, expected):
    require(frame.row[1] == owner and frame.row[4].startswith("0A") and frame.row[5:] ==
            (CORE, token, "System.Array::CopyTo"), f"wrong CopyTo root {frame.row}")
    if token == COPY_TO_I32:
        check_copy_to_i32(frame, expected)
        return
    require(token == COPY_TO_I64, f"unexpected CopyTo token {token}")
    children = [(item.row[2], item.row[3], item.row[4], item.row[6]) for item in frame.children]
    if expected == "wide":
        require(children == [(COPY_TO_I64, "IL_000C", THROW_INDEX, THROW_INDEX)],
                f"wrong wide index failure child: {children}")
        events = list(frame.events())[1:-1]
        require(all(e.row[1] == CORE and e.row[5] == CORE for e in events), "foreign wide edge")
        failures = [(e.row[2], e.row[3]) for e in events if e.event == "throw"]
        require(frame.outcome == frame.children[-1].outcome == "unwind" and
                failures == [(THROW_INDEX, "IL_0007")] and
                any(e.event == "enter" and e.row[7] == "System.ArgumentOutOfRangeException::.ctor"
                    for e in events),
                f"wrong wide index throw path for {frame.row[0]}: {failures}")
        return
    require(children == [(COPY_TO_I64, "IL_0014", COPY_TO_I32, COPY_TO_I32)],
            f"wrong CopyTo(Array, Int64) delegation: {children}")
    require(frame.outcome == frame.children[0].outcome, "mismatched Int64 delegation outcome")
    check_copy_to_i32(frame.children[0], expected)


def check(hosts, runtime, out, caller, rows, baseline):
    images = [runtime / name for name in IMAGES]
    require(all(digest(path) == IMAGES[path.name] for path in images), "wrong framework image")
    blocked(hosts, images[:1], out, caller, "without-core", rows, 5)
    if baseline:
        # On the pre-z735 baseline, methods whose first CopyTo uses Int64 fail
        # verifier operand typing (status 3); methods whose first CopyTo uses
        # Int32 with non-vector, null, or negative operands fail with status 5.
        status3 = {k: v for k, v in rows.items() if STEPS[k][0][0] == COPY_TO_I64}
        status5 = {k: v for k, v in rows.items() if STEPS[k][0][0] == COPY_TO_I32}
        blocked(baseline, images, out, caller, "before-wide", status3, 3)
        blocked(baseline, images, out, caller, "before-bounds", status5, 5)
    sequence = [("Entry::" + name, token, kind) for name, steps in STEPS.items()
                for _ in INPUTS for token, kind in steps]
    owner = digest(caller)
    for group, deps in (("forward", images), ("reverse", images[::-1])):
        trace, frames = run(hosts, deps, out, caller, group, rows)
        require(not native(trace) and not any(row[2:4] in (["10056", "00000010"], ["10056", "00000011"])
                                              for row in trace), "unexpected native transfer")
        copy_frames = []
        for frame in frames:
            if frame.row[6] in (COPY_TO_I32, COPY_TO_I64):
                copy_frames.append(frame)
            else:
                require(frame.row[1] == owner and frame.row[5] == CORE and
                        (frame.row[6], frame.row[7]) in STRING_HELPERS and frame.outcome == "return",
                        f"unexpected non-CopyTo root frame: {frame.row} {frame.outcome}")
        for frame, (name, token, kind) in zip(copy_frames, sequence, strict=True):
            require((frame.row[0], frame.row[6]) == (name, token),
                    f"incorrect CopyTo order: got {(frame.row[0], frame.row[6])}, want {(name, token)}")
            check_root(frame, owner, token, kind)
        print("PASS", group, "rows", len(rows) * len(INPUTS), "CopyTo", len(copy_frames),
              "I32", sum(f.row[6] == COPY_TO_I32 for f in copy_frames),
              "I64", sum(f.row[6] == COPY_TO_I64 for f in copy_frames),
              "string_roots", len(frames) - len(copy_frames))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("ClosedCopyBoundsCases.cs.in"))
    for flag in ("runtime", "hosts", "out"):
        parser.add_argument("--" + flag, type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    args = parser.parse_args()
    args.out.mkdir(parents=True)
    source = program(args.source, "ClosedCopyBoundsCases", tuple(STEPS))
    dll, oracle = reference(args.out, "ClosedCopyBounds", source, tuple(STEPS))
    check(args.hosts, args.runtime, args.out, dll, oracle, args.baseline)
