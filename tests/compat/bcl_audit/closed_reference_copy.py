"""Audit System.Array.CopyTo(Array, Int32) on closed reference vectors.

Use --source ClosedReferenceCopyCases.cs --runtime FX --hosts HOSTS --out NEW.
Optional --baseline HOSTS checks the preceding implementation on the same DLL.
"""
import argparse
from collections import Counter
from pathlib import Path

from array_cast_linked import BULK, CHECK, CONSTRAINED, EACH, IMPL, MISMATCH, SLOW, blocked, copy_frame
from decimal_cases import CORE, IMAGES, INPUTS, digest
from list_add_linked import reference, run
from migration import require
from value_array_linked import MOVE, native, program


COPY_TO = "060002BA"
STEPS = {
    "ToExact": ((COPY_TO, "same"),),
    "Reliable": ((CONSTRAINED, "same"), (CONSTRAINED, "same")),
    "Atomic": ((CONSTRAINED, "reject"),),
    "Partial": ((MOVE, -3),),
    "ToPartial": ((COPY_TO, -3),),
    "Upcast": ((CONSTRAINED, "bulk"),),
    "ToInterface": ((COPY_TO, "bulk"),),
    "Disjoint": ((COPY_TO, "reject"),),
    "Empty": ((COPY_TO, "same"), (COPY_TO, "same")),
    "Recover": ((CONSTRAINED, "reject"), (COPY_TO, -3), (COPY_TO, 3)),
    "TooShort": ((COPY_TO, "size"), (COPY_TO, "same")),
}


def instance(frame, owner, expected):
    require(frame.row[1] == owner and frame.row[4].startswith("0A") and frame.row[5:] ==
            (CORE, COPY_TO, "System.Array::CopyTo"), "wrong CopyTo root")
    children = [(item.row[2], item.row[3], item.row[4], item.row[6]) for item in frame.children]
    calls = [("IL_0004", "0600026B"), ("IL_0016", "0600028C"), ("IL_001E", "06000268"), ("IL_0023", MOVE)]
    require(children == [(COPY_TO, il, token, token) for il, token in calls], "wrong CopyTo calls")
    events = list(frame.events())[1:-1]
    require(all(e.row[1] == CORE and e.row[5] == CORE for e in events), "foreign CopyTo edge")
    entered = Counter(e.row[6] for e in events if e.event == "enter")
    services = Counter(e.row[6] for e in events if e.event == "service")
    failures = [(e.row[2], e.row[3]) for e in events if e.event == "throw"]
    checked = abs(expected) if isinstance(expected, int) else 0
    failed = expected in ("reject", "size", -3)
    require(frame.outcome == frame.children[-1].outcome == ("unwind" if failed else "return"),
            "unexpected copy outcome")
    require(entered[IMPL] == int(expected != "same") and entered[BULK] == int(expected in ("same", "bulk")),
            "unexpected bulk transfer")
    require(entered[SLOW] == int(expected == "reject" or checked > 0) and
            entered[EACH] == int(checked > 0) and entered[CHECK] == checked, "wrong cast progress")
    require(services[MISMATCH] == int(expected == "reject"), "wrong mismatch exception")
    if expected == "size":
        failure = (IMPL, "IL_00C1")
        require(any(e.event == "enter" and e.row[7] == "System.ArgumentException::.ctor"
                    for e in events), "missing destination size exception")
    else:
        failure = ("0600808E", "IL_0008") if checked else (SLOW, "IL_000F")
    require(failures == ([failure] if failed else []), "unexpected managed throw site")


def check(hosts, runtime, out, caller, rows, baseline):
    images = [runtime / name for name in IMAGES]
    require(all(digest(path) == IMAGES[path.name] for path in images), "wrong framework image")
    calls = {name: rows[name] for name, steps in STEPS.items() if any(token == COPY_TO for token, _ in steps)}
    blocked(hosts, images[:1], out, caller, "without-core", calls, 5)
    if baseline:
        blocked(baseline, images, out, caller, "before", calls, 3)
    sequence = [("Entry::" + name, token, kind) for name, steps in STEPS.items()
                for _ in INPUTS for token, kind in steps]
    owner = digest(caller)
    for group, deps in (("forward", images), ("reverse", images[::-1])):
        trace, frames = run(hosts, deps, out, caller, group, rows)
        require(not native(trace) and not any(row[2:4] in (["10056", "00000010"], ["10056", "00000011"])
                                              for row in trace), "unexpected native transfer")
        for frame, (name, token, kind) in zip(frames, sequence, strict=True):
            require((frame.row[0], frame.row[6]) == (name, token), "incorrect transfer order")
            if token == COPY_TO:
                instance(frame, owner, kind)
            else:
                copy_frame(frame, owner, kind)
        print("PASS", group, "roots", len(frames), "CopyTo", sum(f.row[6] == COPY_TO for f in frames))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("source", "runtime", "hosts", "out"):
        parser.add_argument("--" + flag, type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    args = parser.parse_args()
    args.out.mkdir(parents=True)
    source = program(args.source, "ClosedReferenceCopyCases", STEPS)
    dll, oracle = reference(args.out, "ClosedReferenceCopy", source, tuple(STEPS))
    check(args.hosts, args.runtime, args.out, dll, oracle, args.baseline)
