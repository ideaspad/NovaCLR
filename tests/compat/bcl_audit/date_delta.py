"""TASK-042. Check DateTime differences and fixed-offset calendar shifts on .NET 10.0.14.

Run with --hosts HOSTS --runtime FX --out NEW [--source DateDelta.cs].
An optional --baseline HOSTS checks NY17 with the split and date-unit changes.
"""
import argparse
from collections import Counter
from contextlib import closing
from pathlib import Path

from date_shift import root_site, type_ref
from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from joint_pe import Image
from list_add_linked import reference
from migration import require


# A bare RID identifies a direct call in the entry being tested. Supply an
# application method name when a shared helper owns the actual call site.
DATE, SPAN, OFFSET, TICKS, UTC, DURATION = 0x10AF, 0x251A, 0x1160, 0x1105, 0x1180, 0x251F
SOURCE, DELTA = ("Source", DATE), ("Delta", SPAN)
PAIR = (("Left", DATE), ("Right", DATE))
STAMPS = (("Stamp", TICKS), ("Stamp", 0x10FD))
WALL = (("Wall", UTC), ("Wall", 0x117D))
FIXED = (("Offset", SPAN), ("Offset", OFFSET))
ZONES = (("East", SPAN), ("East", OFFSET), ("West", SPAN), ("West", OFFSET))
MONTH, YEAR, LENGTH = 0x1189, 0x118C, 0x09E2
ROOTS = {
    "DifferenceLow": (*PAIR, 0x1114, DURATION),
    "DifferenceHigh": (*PAIR, 0x1130, DURATION),
    "Difference": (*PAIR, 0x1114, DURATION, 0x1130, DURATION, TICKS, TICKS),
    "Subtract": (SOURCE, DELTA, 0x1115, *STAMPS),
    "Minus": (SOURCE, DELTA, 0x112F, *STAMPS),
    "Add": (SOURCE, DELTA, 0x10CE, *STAMPS),
    "Plus": (SOURCE, DELTA, 0x112E, *STAMPS),
    "Months": (SOURCE, 0x10D5, *STAMPS),
    "Years": (SOURCE, 0x10DA, *STAMPS),
    "DayOnly": (0x1063, 0x106B, 0x106C, 0x1069),
    "UtcLow": (*ZONES, 0x11A5, DURATION),
    "UtcHigh": (*ZONES, 0x11C1, DURATION),
    "UtcDifference": (*ZONES, 0x11A5, DURATION, 0x11C1, DURATION, UTC, UTC),
    "OffsetSubtract": (*FIXED, DELTA, 0x11A6, *WALL),
    "OffsetMinus": (*FIXED, DELTA, 0x11C0, *WALL),
    "OffsetAdd": (*FIXED, DELTA, 0x1183, *WALL),
    "OffsetPlus": (*FIXED, DELTA, 0x11BF, *WALL),
    "OffsetMonths": (*FIXED, MONTH, *WALL),
    "OffsetYears": (*FIXED, YEAR, *WALL),
    "MonthGap": (*FIXED, MONTH, 0x11A5, DURATION),
    "TickLimit": (DATE, SPAN, 0x1115, *STAMPS),
    "UtcLimit": (SPAN, OFFSET, DELTA, 0x11C0, *WALL),
    "MonthLimit": (*FIXED, MONTH, *WALL),
    "YearLimit": (*FIXED, YEAR, *WALL),
}
NAMES = tuple(ROOTS)
LIMITS = {"TickLimit": 0x1115, "UtcLimit": 0x11C0, "MonthLimit": MONTH, "YearLimit": YEAR}


def expected():
    for name, sequence in ROOTS.items():
        for x in INPUTS:
            fault = None
            if name == "TickLimit" and x:
                fault = 0x10B7
            if name == "UtcLimit" and x:
                # A one-tick delta crosses the UTC boundary only. A whole day
                # also moves the displayed clock outside the DateTime range.
                fault = 0x11D0 if abs(x) == 1 else 0x10B7
            if name in ("MonthLimit", "YearLimit") and abs(x) > 1:
                fault = 0x10D6 if name == "MonthLimit" else 0x10DB
            for item in sequence:
                owner, rid = item if isinstance(item, tuple) else (name, item)
                if fault and rid == LIMITS[name]:
                    yield name, owner, rid, fault
                    yield name, owner, LENGTH, None
                    break
                yield name, owner, rid, None


# (caller RID, IL offset, target RID) in the locked CoreLib. The subtraction
# paths must take both operands from the same clock and preserve all 64 bits.
CALLS = {
    (0x1115, 1, TICKS): 15, (0x1115, 26, 0x10B7): 4, (0x1115, 32, 0x10CD): 11, (0x1115, 38, 0x10AD): 11,
    (0x112F, 2, TICKS): 15, (0x112F, 27, 0x10B7): 2, (0x112F, 34, 0x10CD): 13, (0x112F, 40, 0x10AD): 13,
    (0x10CE, 7, 0x10D8): 10, (0x10D8, 1, TICKS): 10, (0x10D8, 27, 0x10CD): 10, (0x10D8, 33, 0x10AD): 10,
    (0x112E, 2, TICKS): 10, (0x112E, 34, 0x10CD): 10, (0x112E, 40, 0x10AD): 10,
    (0x1063, 15, 0x105E): 5, (0x105D, 17, 0x10AE): 10, (0x105C, 2, TICKS): 10,
    (0x10D5, 7, 0x10D6): 25, (0x10D6, 21, 0x2140): 2, (0x10D6, 40, 0x10F2): 23,
    (0x10D6, 112, 0x110A): 23, (0x10D6, 119, 0x10A8): 8, (0x10D6, 126, 0x10A9): 15,
    (0x10D6, 139, 0x1CD9): 23, (0x10D6, 151, 0x1CD9): 23, (0x10D6, 173, 0x10E0): 23,
    (0x10D6, 199, 0x10CC): 23, (0x10D6, 217, 0x10CD): 23, (0x10D6, 223, 0x10AD): 23,
    (0x10DA, 7, 0x10DB): 20, (0x10DB, 21, 0x2143): 2, (0x10DB, 40, 0x10F2): 18,
    (0x10DB, 68, 0x10E0): 18, (0x10DB, 86, 0x110A): 18, (0x10DB, 95, 0x10A9): 6,
    (0x10DB, 106, 0x1CD9): 6, (0x10DB, 136, 0x10A8): 12, (0x10DB, 147, 0x1CD9): 12,
    (0x10DB, 178, 0x10CC): 18, (0x10DB, 196, 0x10CD): 18, (0x10DB, 202, 0x10AD): 18,
    (0x10F2, 9, 0x10F3): 41, (0x10F3, 35, 0x064C): 41, (0x064C, 10, 0x2A7F): 41, (0x10F3, 61, 0x063A): 41,
    (OFFSET, 2, 0x11BB): 80, (0x11BB, 2, DURATION): 80, (0x11BB, 17, DURATION): 80,
    (OFFSET, 8, 0x10AC): 80, (OFFSET, 14, 0x11BC): 80, (OFFSET, 19, 0x115F): 80,
    (0x11BC, 2, TICKS): 124, (0x11BC, 9, DURATION): 124, (0x11BC, 27, 0x11D0): 2,
    (0x11BC, 32, 0x10AE): 122, (0x10AE, 1, 0x10AD): 182,
    (0x1171, 1, UTC): 50, (0x1171, 21, 0x10AE): 50, (0x118D, 8, 0x117C): 44, (0x117C, 14, SPAN): 44,
    (0x118D, 13, 0x11BC): 44, (0x118D, 18, 0x115F): 42, (0x10B7, 32, 0x213F): 6, (0x11D0, 5, 0x2124): 2,
}
for method, getter, site, visits in ((0x1114, TICKS, 1, 10), (0x1130, TICKS, 2, 10),
                                     (0x11A5, UTC, 1, 15), (0x11C1, UTC, 2, 10)):
    CALLS[method, site, getter] = CALLS[method, site + 7, getter] = CALLS[method, site + 13, SPAN] = visits
for method, shift in ((0x106B, 0x10D5), (0x106C, 0x10DA)):
    CALLS[method, 1, 0x105D] = CALLS[method, 10, shift] = CALLS[method, 15, 0x105C] = CALLS[method, 20, 0x105E] = 5
for method, shift, total, success in ((0x11A6, 0x1115, 5, 5), (0x1183, 0x10CE, 5, 5), (0x11BF, 0x112E, 5, 5),
                                      (0x11C0, 0x112F, 10, 8), (MONTH, 0x10D5, 15, 13), (YEAR, 0x10DA, 10, 8)):
    operator = method in (0x11BF, 0x11C0)
    CALLS[method, 4 if operator else 2, 0x1171] = total
    CALLS[method, 10 if operator else 11, shift] = total
    CALLS[method, 15 if operator else 16, 0x118D] = success
SERVICES = {
    (0x10A9, 5, 0x812F): 21, (0x10A8, 5, 0x812F): 20, (0x1CD9, 22, 0x8364): 64,
    (0x213F, 5, 0x1F56): 6, (0x2124, 5, 0x1F56): 2, (0x2140, 5, 0x1F56): 2, (0x2143, 5, 0x1F56): 2,
    (0x10B7, 37, 0x0CA0): 6, (0x11D0, 10, 0x0CA0): 2, (0x10D6, 26, 0x0CA0): 2, (0x10DB, 26, 0x0CA0): 2,
}


def verify_frames(frames, trace, client, stamp, core):
    remap = {}
    for rid in range(1, client.counts[1] + 1):
        if client.string(client.row(1, rid)[1]) not in ("DateTime", "DateOnly", "DateTimeOffset", "TimeSpan",
                                                        "DateTimeKind"):
            continue
        owner = type_ref(client, rid)
        local = next(i for i in range(1, core.counts[2] + 1) if core.type_name(i) == owner)
        require(0x20 <= local < 0x1000 and rid < 0x20, "unexpected TypeDefOrRef width")
        remap[b"\x11" + (0x8000 | local << 2).to_bytes(2, "big")] = bytes((0x11, (rid << 2) | 1))
    require(len(remap) == 5, "missing date TypeRef")
    generic = {"0A0000FA": "06002A7F", "0A0000FF": "06001CD9", "2B0000AF": "0600812F", "2B0004B3": "06008364"}
    calls, services, outcomes = Counter(), Counter(), Counter()
    dispatch = []
    for frame, (name, owner, rid, fault) in zip(frames, expected(), strict=True):
        entry, src, caller, site, operand, target, token, label = frame.row
        method = core.method(token)
        require(entry == "Entry::" + name and client.method(caller).full_name == "Entry::" + owner and
                src == stamp and target == CORE and token == f"06{rid:06X}" and method.ordinary_il() and
                label == method.full_name and frame.outcome == ("unwind" if fault else "return"), str(frame.row))
        opcode = root_site(client, caller, site, operand, method, remap)
        dispatch.extend((["Entry::" + owner, site, opcode, operand, entry, caller],
                         [label, site, "20001" if fault else "20000", token, entry, caller]))
        throws = []
        for event in frame.events():
            outcomes[event.event] += 1
            start, src, parent, loc, via, dst, child, full = event.row
            if event.event == "throw":
                require(core.method(parent).code[int(loc[3:], 16)] == 0x7A, "missing throw instruction")
                throws.append(int(parent[2:], 16))
            if event.event not in ("enter", "service") or event.row == frame.row:
                continue
            body = core.method(child)
            code, reference = core.site(parent, loc, via)
            require(start == entry and src == dst == CORE and generic.get(via, via) == child and
                    full == body.full_name and body.ordinary_il() and code[:2] in ("28", "73") and
                    reference[0] == body.name, str(event))
            edges = calls if event.event == "enter" else services
            edges[int(parent[2:], 16), int(loc[3:], 16), int(child[2:], 16)] += 1
        require(throws == ([fault] if fault else []), "wrong date exception origin")
    require(calls == CALLS and services == SERVICES, "wrong nested date calls")
    require(outcomes == {"enter": 3016, "return": 2982, "service": 129, "unwind": 34, "throw": 12},
            "unexpected date outcomes")
    sites = {(row[0], row[1]) for row in dispatch}
    require([row for row in trace if (row[0], row[1]) in sites or row[2] in ("20000", "20001")] == dispatch,
            "dispatch and managed events disagree")
    native = Counter((r[4], r[2], r[3]) for r in trace if 0x10000 <= int(r[2], 16) < 0x20000)
    allowed = {("Entry::" + n, "10089", "0000000A"): 2 if m in (MONTH, YEAR) else 4 for n, m in LIMITS.items()}
    allowed["Entry::UtcDifference", "10079", "00000000"] = 5
    require(native == allowed, "unexpected fallback outside ParamName and GC.Collect")
    print(f"PASS {len(frames)} roots, {outcomes['enter']} IL entries, {outcomes['unwind']} unwinds")


def variants(core, data):
    def il(rid, pattern):
        method = core.method(f"06{rid:06X}")
        start = core.offset(method.rva)
        start += 1 if data[start] & 3 == 2 else 4 * (core.u16(start) >> 12)
        op = bytes.fromhex(pattern)
        require(data[start:start + len(method.code)] == method.code and method.code.count(op) == 1,
                "unexpected method body")
        return start + method.code.index(op)

    header = core.offset(core.method("0600118C").rva)
    locals_token = core.u32(header + 8)
    require(data[header] & 3 == 3 and locals_token >> 24 == 17, "missing date temporary")
    index = core.row(17, locals_token & 0xFFFFFF)[0]
    require(core.blob(index).hex() == "070111845c", "unexpected wall clock type")
    local = core.streams["#Blob"][0] + index + 1
    start, size, _ = core.tables[6]
    month = start + (0x1189 - 1) * size
    for label, name, at, before, after, status in (
        ("private-month", "OffsetMonths", month + 6, "8600", "8100", 5),
        ("offset-local", "OffsetYears", local + 3, "845c", "8468", 5),
        ("tick-overload", "MonthGap", il(0x1189, "28d5100006") + 1, "d5", "d8", 3),
        ("receiver", "OffsetYears", il(0x118C, "12000328") + 1, "00", "01", 3),
        ("wrong-difference", "DifferenceLow", il(0x1114, "0f01280511") + 1, "01", "00", 5),
        ("wrong-field", "Subtract", il(0x1115, "7bec060004") + 1, "ec060004", "f5030004", 5),
        ("wrong-utc", "UtcHigh", il(0x11C1, "0f012880110006") + 3, "80110006", "7c110006", 3),
    ):
        patch = bytes.fromhex(after)
        require(data[at:at + len(patch)].hex() == before, "wrong variant location")
        yield label, name, data[:at] + patch + data[at + len(patch):], status


def verify(hosts, runtime, out, source, baseline):
    out.mkdir(parents=True)
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "unknown framework")
    caller, oracle = reference(out, "DateDelta", source.read_text(encoding="utf-8"), NAMES)
    stamp = digest(caller)
    print("DateDelta.dll", stamp)
    with closing(Image(caller, stamp)) as client, closing(Image(fx[1], CORE)) as core:
        if baseline:
            prior, trace, _ = capture(baseline, fx, out, caller, "baseline", NAMES, oracle)
            failures = Counter((n, code) for (n, x), (value, code) in prior.items()
                               if (value, code) != (oracle[n][INPUTS.index(x)], 0))
            require(failures == {("MonthLimit", 6): 2, ("YearLimit", 6): 2} and
                    Counter(r[3] for r in trace if r[2] == "100D9") == {"0000001B": 15, "0000001C": 10},
                    "unexpected NY17 baseline")
            _, trace, frames = capture(baseline, [], out, caller, "baseline-empty", NAMES, oracle)
            legacy = {f"{i:08X}": n for i, n in enumerate((25, 20, 20, 30, 45), 0x1B)}
            require(not frames and Counter(r[3] for r in trace if r[2] == "100D9" and r[3] in legacy) == legacy,
                    "unexpected legacy arithmetic dispatch")

        def positive(label, deps):
            values, trace, frames = capture(hosts, deps, out, caller, label, NAMES, oracle)
            require(all(values[n, x] == (v, 0) for n in NAMES for x, v in zip(INPUTS, oracle[n])),
                    "wrong date arithmetic result")
            verify_frames(frames, trace, client, stamp, core)
            return trace, frames

        def reject(label, deps, names, status):
            values, trace, frames = capture(hosts, deps, out, caller, label, names, oracle)
            require(not trace and not frames and all(code == status for _, code in values.values()),
                    label + " should fail before dispatch")

        initial = positive("forward", fx)
        reject("empty", [], NAMES, 5)
        reject("missing-core", fx[:1], NAMES, 5)
        reject("missing-runtime", fx[1:], NAMES, 5)
        reject("duplicate", [*fx, fx[1]], ("OffsetMonths",), 5)
        changed = out / "invalid-date.dll"
        try:
            for label, name, data, status in variants(core, fx[1].read_bytes()):
                changed.write_bytes(data)
                reject(label, [fx[0], changed], (name,), status)
        finally:
            changed.unlink(missing_ok=True)
        require(digest(caller) == stamp and all(digest(p) == IMAGES[p.name] for p in fx), "original images changed")
        require(positive("reverse", fx[::-1]) == initial, "changed events after rejection or reverse loading")
        print("PASS 400 rejected inputs and reverse-order recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("--hosts", "--runtime", "--out"):
        parser.add_argument(flag, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("DateDelta.cs"))
    parser.add_argument("--baseline", type=Path)
    options = parser.parse_args()
    verify(options.hosts, options.runtime, options.out, options.source, options.baseline)
