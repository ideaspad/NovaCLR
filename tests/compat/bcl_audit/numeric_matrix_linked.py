"""Verify primitive matrix Copy, ConstrainedCopy and Clear on .NET 10.0.14 x64.

Use --runtime FRAMEWORK --hosts HOSTS --out NEW. The reference and both
NovaCLR hosts consume the same C# 14 fixture, including negative Copy guards.
"""

import argparse
from collections import Counter
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from list_add_linked import reference, run
from migration import require
from value_array_linked import CLEAR, COPY, MOVE, RANGE, native, program


CONSTRAINED = "0600027D"
IMPL = "06000280"
MEMMOVE = "06001EAB"
WIPE = "06001EAC"
# The last field counts guards reached in CopyImpl. Both index checks
# eventually throw from the same generic method and instruction.
NEGATIVE = ("06000CA8", "IL_001D", 1)
SOURCE = ("06000CAC", "IL_0023", 3)
DESTINATION = ("06000CAC", "IL_0023", 6)
RANK = (IMPL, "IL_0041", 0)
SHORT_SOURCE = (IMPL, "IL_0087", 4)
SHORT_DESTINATION = (IMPL, "IL_00C1", 7)
CLEAR_ERROR = ("06002449", "IL_0005")
CHECKS = (
    ("IL_0049", "06000CB1"), ("IL_0050", "0600028C"), ("IL_005D", "06000CB7"),
    ("IL_0071", "06000269"), ("IL_008A", "0600028C"), ("IL_0097", "06000CB7"),
    ("IL_00AB", "06000269"),
)
ROOTS = {
    "IntRanges": (RANGE, CLEAR),
    "IntRows": (MOVE, COPY),
    "Overlap": (MOVE, MOVE, MOVE),
    "LongBits": (COPY, MOVE, RANGE, CLEAR),
    "Bounds": (MOVE, COPY, RANGE),
    "Empty": (COPY, MOVE, RANGE, CLEAR),
    "ClearFaults": (RANGE, RANGE, RANGE, RANGE),
    "CopyFaults": (COPY, MOVE, MOVE, COPY, MOVE),
    "ExtentFaults": (MOVE, MOVE, CONSTRAINED, CONSTRAINED),
    "RankFault": (MOVE,),
    "Unsigned": (MOVE, RANGE),
    "WideBounds": (CONSTRAINED, RANGE, COPY),
    "Large": (MOVE, RANGE),
}
THROWS = {
    "ClearFaults": (CLEAR_ERROR,) * 3,
    "CopyFaults": (SHORT_SOURCE, SOURCE, SHORT_DESTINATION, NEGATIVE),
    "ExtentFaults": (SHORT_SOURCE, SHORT_SOURCE, SHORT_DESTINATION),
    "RankFault": (RANK,),
}


def check_failure(events, entered, services, fault):
    wanted = {token for _, token in CHECKS}
    checks = tuple((e.row[3], e.row[6]) for e in events if e.event == "enter"
                   and e.row[2] == IMPL and e.row[6] in wanted)
    require(checks == CHECKS[:fault[2]], "wrong CopyImpl guard order")
    constructor = "06001CBD" if fault == RANK else "06000C8A"
    require(entered[constructor] == entered["0600243E"] == entered["060005AB"] ==
            entered["060005AA"] == entered["060006ED"] == 1, "incomplete exception constructors")
    guard = fault[0] != IMPL
    require(entered["06000CA2"] == int(guard) and entered["060005BC"] == 2 + int(guard),
            "missing original exception constructor or HResult writes")
    require(services["06001F58"] + services["06001F59"] == int(guard), "unexpected Format service")
    if not guard:
        return
    negative = fault == NEGATIVE
    caller = "06000CB1" if negative else "06000CB7"
    spec = "2B000214" if negative else "2B00021A"
    getter = "0600217A" if negative else "0600217E"
    formatter = "06001F58" if negative else "06001F59"
    expected = [
        ("enter", caller, "IL_0010" if negative else "IL_0014", spec, fault[0]),
        ("enter", fault[0], "IL_0007", getter, getter),
        ("service", getter, "IL_0005", "06001F56", "06001F56"),
        ("service", fault[0], "IL_0013" if negative else "IL_0019", formatter, formatter),
        ("enter", fault[0], "IL_0018" if negative else "IL_001E", "06000CA2", "06000CA2"),
    ]
    observed = [(e.event, *e.row[2:5], e.row[6]) for e in events if e.event in {"enter", "service"}
                and e.row[6] in {fault[0], getter, "06001F56", formatter, "06000CA2"}]
    require(observed == expected, "incomplete original guard, resource, format or range constructor")


def check_transfer(frame, owner, name, token, fault):
    row = frame.row
    copy = token in {COPY, MOVE, CONSTRAINED}
    method = "ConstrainedCopy" if token == CONSTRAINED else "Copy" if copy else "Clear"
    require(row[0] == "Entry::" + name and row[1] == owner and row[4].startswith("0A") and
            row[5:] == (CORE, token, "System.Array::" + method), "wrong matrix caller, image or definition")
    events = list(frame.events())
    require(events[0].event == "enter" and frame.outcome == ("unwind" if fault else "return"),
            "incomplete matrix operation")
    children = events[1:-1]
    require(all(event.row[1] == CORE and event.row[5] == CORE for event in children), "foreign transfer body")
    entered = Counter(event.row[6] for event in children if event.event == "enter")
    services = Counter(event.row[6] for event in children if event.event == "service")
    throws = [(event.row[2], event.row[3]) for event in children if event.event == "throw"]
    require(throws == ([fault[:2]] if fault else []), "wrong original fault location")
    require(not (entered["0600036C"] or entered["06001EB7"] or services["06000360"]),
            "reference write barrier on primitive payload")
    require(entered[IMPL] == int(copy), "matrix copy did not pass through CopyImpl")
    if fault:
        require(not (entered[MEMMOVE] or entered[WIPE] or services["0600035E"] or services["0600035F"]),
                "data operation on a rejected range")
        if copy:
            check_failure(children, entered, services, fault)
        return
    require(entered["06008143"] == 1 and entered[MEMMOVE] == int(copy) and entered[WIPE] == int(not copy),
            "wrong numeric SpanHelpers route")
    if copy:
        bounds = 4 if token == COPY else 2
        require(entered["0600028C"] == entered["06008117"] == entered["0600814A"] == bounds,
                "missing original first dimension bounds")
        require(entered["06007BAA"] == 2, "missing matrix payloads")
    elif token == RANGE:
        require(entered["06008149"] == entered["0600814A"] == 1, "clear skipped matrix bounds")
    else:
        require(entered["06007BAA"] == 1, "missing whole-array payload")
    if name == "Large":
        require(services["0600035F" if copy else "0600035E"] == 1, "missing pinned byte import")


def replay(args, caller, rows, roots=ROOTS, throws=THROWS):
    images = [args.runtime / name for name in IMAGES]
    require(all(digest(path) == IMAGES[path.name] for path in images), "framework image mismatch")
    require(tuple(rows) == tuple(roots), "wrong matrix fixture")
    for name, values in rows.items():
        require(values == [x ^ 23 for x in INPUTS], "matrix assertion failed in reference " + name)
    expected = []
    for name, calls in roots.items():
        faults = throws.get(name, ())
        require(len(faults) <= len(calls), "more expected faults than calls")
        expected.extend((name, token, faults[i] if i < len(faults) else None)
                        for _ in INPUTS for i, token in enumerate(calls))
    for group, order in (("forward", images), ("reverse", images[::-1])):
        trace, frames = run(args.hosts, order, args.out, caller, group, rows)
        require(not native(trace), "unexpected native copy or clear")
        require(not any(row[2:4] == ["10056", "00000011"] for row in trace), "native constrained copy")
        transfers = [frame for frame in frames if frame.row[7].startswith("System.Array::")]
        require(len(transfers) == len(expected), "unexpected transfer count")
        owner = digest(caller)
        for frame, (name, token, fault) in zip(transfers, expected, strict=True):
            check_transfer(frame, owner, name, token, fault)
        print(group, len(rows) * len(INPUTS), "rows", len(transfers), "original transfers",
              sum(frame.outcome == "unwind" for frame in transfers), "expected original throws")


def verify(args):
    args.out.mkdir(parents=True)
    source = program(args.source, "NumericMatrixCases", tuple(ROOTS))
    caller, rows = reference(args.out, "NumericMatrix", source, tuple(ROOTS))
    replay(args, caller, rows)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("NumericMatrixCases.cs.in"))
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    verify(parser.parse_args())
