"""TASK-042. DateTime and DateTimeOffset unit shifts against .NET 10.0.14.

Run with --hosts HOSTS --runtime FX --out NEW [--source DateUnits.cs].
An optional --baseline HOSTS checks the pre-migration NY16 + Z674 dispatch.
"""
import argparse
from collections import Counter
from contextlib import closing
from pathlib import Path

from date_shift import root_site, type_ref
from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from joint_pe import Image
from migration import require
from list_add_linked import reference


# MethodDef RIDs are interpreted only against the hash-pinned CoreLib.
NEW, DATE, TIME, TICKS, KIND, SHIFT = 0x10AF, 0x10F1, 0x1106, 0x1105, 0x10FD, 0x10D8
STAMP, OFFSET, WALL = (TICKS, KIND), (0x251A, 0x1160), (0x1180, 0x117D)
DAY, HOUR, MILLI, MICRO, MINUTE, SECOND = 0x10D0, 0x10D1, 0x10D2, 0x10D3, 0x10D4, 0x10D7
UNITS = {"Days": DAY, "Hours": HOUR, "Minutes": MINUTE, "Seconds": SECOND, "Millis": MILLI, "Micros": MICRO}
WRAPPERS = {DAY: 0x1184, HOUR: 0x1185, MINUTE: 0x1188, SECOND: 0x118A, MILLI: 0x1186, MICRO: 0x1187}
LENGTH = 0x09E2
ROOTS = {
    "Date": (NEW, DATE, *STAMP),
    "Clock": (NEW, TIME, 0x251F),
    "Back": (NEW, DATE, TIME, 0x251F, SHIFT, TICKS, TICKS, KIND),
    "Ticks": (NEW, SHIFT, *STAMP),
    **{name: (NEW, rid, *STAMP) for name, rid in UNITS.items()},
    "OffsetDate": (*OFFSET, 0x1172, *STAMP),
    "OffsetClock": (*OFFSET, 0x1181, 0x251F),
    "OffsetTicks": (*OFFSET, 0x118B, *WALL),
    **{"Offset" + name: (*OFFSET, WRAPPERS[rid], *WALL) for name, rid in UNITS.items()},
    "TickLimit": (NEW, SHIFT, *STAMP),
    "DayLimit": (NEW, DAY, *STAMP),
    "DateLimit": (NEW, MICRO, *STAMP),
    "UtcLimit": (*OFFSET, WRAPPERS[MICRO], *WALL),
    "Recover": (*OFFSET, WRAPPERS[HOUR], *OFFSET, WRAPPERS[SECOND], *WALL, LENGTH),
}
NAMES = tuple(ROOTS)
FAULTS = {"TickLimit": (SHIFT, 0x10B7), "DayLimit": (DAY, 0x10B8), "DateLimit": (MICRO, 0x10B7),
          "UtcLimit": (WRAPPERS[MICRO], 0x11D0), "Recover": (WRAPPERS[HOUR], 0x10B8)}


def expected():
    for name, sequence in ROOTS.items():
        for x in INPUTS:
            for rid in sequence:
                owner = name
                if rid == NEW and name not in ("TickLimit", "DateLimit"):
                    owner = "Edge" if name in ("Date", "Clock", "Back") else "Source"
                elif rid in OFFSET and name != "UtcLimit":
                    owner = "Offset"
                elif rid in STAMP and name != "Back":
                    owner = "Stamp"
                elif rid in WALL:
                    owner = "Wall"
                if name in FAULTS and rid == FAULTS[name][0] and (x or name == "Recover"):
                    yield name, owner, rid, FAULTS[name][1]
                    if name != "Recover":
                        yield name, name, LENGTH, None
                        break
                else:
                    yield name, owner, rid, None


# (parent, IL offset, callee) and exact number of visits. The outer unit
# check, AddTicks overflow and UTC validation have distinct failure sites.
CALLS = {
    (DATE, 1, 0x10CC): 15, (DATE, 27, 0x10CD): 15, (DATE, 33, 0x10AD): 15,
    (TIME, 1, 0x10CC): 15, (TIME, 16, 0x251A): 15,
    (SHIFT, 1, TICKS): 96, (SHIFT, 27, 0x10CD): 88, (SHIFT, 33, 0x10AD): 88, (SHIFT, 21, 0x10B7): 8,
    (0x10CF, 1, 0x0637): 85, (0x0637, 1, 0x0D4F): 85, (0x0637, 16, 0x0D50): 85,
    (0x10CF, 10, 0x10B8): 9, (0x10CF, 16, 0x0692): 76, (0x10CF, 41, SHIFT): 76,
    (0x1160, 2, 0x11BB): 60, (0x11BB, 2, 0x251F): 60, (0x11BB, 17, 0x251F): 60,
    (0x1160, 8, 0x10AC): 60, (0x1160, 14, 0x11BC): 60, (0x1160, 19, 0x115F): 60,
    (0x11BC, 2, TICKS): 105, (0x11BC, 9, 0x251F): 105, (0x11BC, 27, 0x11D0): 4,
    (0x11BC, 32, 0x10AE): 101, (0x10AE, 1, 0x10AD): 161,
    (0x1172, 1, 0x1171): 5, (0x1172, 9, DATE): 5, (0x1181, 1, 0x1171): 5, (0x1181, 9, TIME): 5,
    (0x1171, 1, 0x1180): 60, (0x1171, 21, 0x10AE): 60,
    (0x118D, 8, 0x117C): 45, (0x117C, 14, 0x251A): 45, (0x118D, 13, 0x11BC): 45, (0x118D, 18, 0x115F): 41,
    (0x10B7, 32, 0x213F): 8, (0x10B8, 5, 0x2137): 9, (0x11D0, 5, 0x2124): 4,
}
for unit, visits in ((DAY, 15), (HOUR, 15), (MINUTE, 10), (SECOND, 15), (MILLI, 10), (MICRO, 20)):
    CALLS[unit, 14 if unit == MICRO else 17, 0x10CF] = visits
for unit, wrapper in {**WRAPPERS, SHIFT: 0x118B}.items():
    visits = 10 if unit in (HOUR, SECOND, MICRO) else 5
    CALLS[wrapper, 2, 0x1171] = CALLS[wrapper, 11, unit] = visits
    CALLS[wrapper, 16, 0x118D] = 5 if unit == HOUR else visits
SERVICES = {
    (0x0D4F, 1, 0x8369): 85, (0x0D50, 1, 0x8369): 85, (0x0692, 4, 0x062E): 76,
    (0x213F, 5, 0x1F56): 8, (0x2137, 5, 0x1F56): 9, (0x2124, 5, 0x1F56): 4,
    (0x10B7, 37, 0x0CA0): 8, (0x10B8, 10, 0x0CA0): 9, (0x11D0, 10, 0x0CA0): 4,
}


def verify_frames(frames, trace, client, stamp, core):
    remap = {}
    for rid in range(1, client.counts[1] + 1):
        if client.string(client.row(1, rid)[1]) not in ("DateTime", "DateTimeOffset", "TimeSpan", "DateTimeKind"):
            continue
        owner = type_ref(client, rid)
        local = next(i for i in range(1, core.counts[2] + 1) if core.type_name(i) == owner)
        require(0x20 <= local < 0x1000 and rid < 0x20, "unexpected TypeDefOrRef width")
        remap[b"\x11" + (0x8000 | local << 2).to_bytes(2, "big")] = bytes((0x11, (rid << 2) | 1))
    require(len(remap) == 4, "missing time TypeRef")
    generic = {"2B000239": "06008369", "2B00023A": "06008369"}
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
                require(core.method(parent).code[int(loc[3:], 16)] == 0x7A, "expected throw instruction")
                throws.append(int(parent[2:], 16))
            if event.event not in ("enter", "service") or event.row == frame.row:
                continue
            body = core.method(child)
            code, reference = core.site(parent, loc, via)
            require(start == entry and src == dst == CORE and generic.get(via, via) == child and
                    full == body.full_name and code[:2] in ("28", "73") and reference[0] == body.name, str(event))
            if child == "0600062E":
                require(event.event == "service" and not body.rva and body.impl == 0x1000 and
                        body.full_name == "System.Math::ModF", "invalid ModF service")
            else:
                require(body.ordinary_il(), "missing managed body")
            edges = calls if event.event == "enter" else services
            edges[int(parent[2:], 16), int(loc[3:], 16), int(child[2:], 16)] += 1
        require(throws == ([fault] if fault else []), "wrong throw origin")
    require(calls == CALLS and services == SERVICES, "unexpected shift edge or service")
    require(outcomes == {"enter": 2723, "return": 2651, "service": 288, "unwind": 72, "throw": 21},
            "unexpected call outcomes")
    sites = {(row[0], row[1]) for row in dispatch}
    require([row for row in trace if (row[0], row[1]) in sites or row[2] in ("20000", "20001")] == dispatch,
            "dispatch and managed frames disagree")
    native = Counter((r[4], r[2], r[3]) for r in trace if 0x10000 <= int(r[2], 16) < 0x20000)
    permitted = {("Entry::" + n, "10089", "0000000A"): 5 if n == "Recover" else 4 for n in FAULTS}
    permitted["Entry::Recover", "10079", "00000000"] = 5
    require(native == permitted, "unexpected native route outside ParamName and GC.Collect")
    print(f"PASS {len(frames)} roots, {outcomes['enter']} IL entries, {outcomes['unwind']} unwinds")


def mutations(core, data):
    def il(rid, pattern):
        method = core.method(f"06{rid:06X}")
        start = core.offset(method.rva)
        start += 1 if data[start] & 3 == 2 else 4 * (core.u16(start) >> 12)
        op = bytes.fromhex(pattern)
        require(data[start:start + len(method.code)] == method.code and method.code.count(op) == 1,
                "unexpected implementation body")
        return start + method.code.index(op)

    def local(rid, expected):
        header = core.offset(core.method(f"06{rid:06X}").rva)
        token = core.u32(header + 8)
        require(data[header] & 3 == 3 and token >> 24 == 17, "missing local signature")
        index = core.row(17, token & 0xFFFFFF)[0]
        require(core.blob(index).hex() == expected, "unexpected local signature")
        return core.streams["#Blob"][0] + index + 1

    start, size, _ = core.tables[6]
    unit = start + (0x10CF - 1) * size
    for label, name, at, before, after, status in (
        ("helper-flags", "Days", unit + 4, "0001", "0000", 5),
        ("helper-scope", "Hours", unit + 6, "8100", "8600", 5),
        ("fraction", "Minutes", local(0x10CF, "07030d0d0a") + 3, "0d", "0c", 5),
        ("unsigned-ticks", "OffsetMillis", local(0x10CF, "07030d0d0a") + 4, "0a", "0b", 5),
        ("wrong-receiver", "Seconds", il(0x10D7, "020321"), "02", "03", 3),
        ("wrong-width", "Micros", il(0x10D3, "1f0a6a28") + 2, "6a", "6c", 3),
        ("foreign-result", "OffsetDays", local(0x1184, "070111845c") + 3, "845c", "8468", 5),
        ("bad-modf", "Days", il(0x0692, "282e060006") + 1, "2e060006", "2d060006", 5),
    ):
        patch = bytes.fromhex(after)
        require(data[at:at + len(patch)].hex() == before, "unexpected variant location")
        yield label, name, data[:at] + patch + data[at + len(patch):], status


def verify(hosts, runtime, out, source, baseline):
    out.mkdir(parents=True)
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "unknown framework")
    caller, oracle = reference(out, "DateUnits", source.read_text(encoding="utf-8"), NAMES)
    stamp = digest(caller)
    print("DateUnits.dll", stamp)
    with closing(Image(caller, stamp)) as client, closing(Image(fx[1], CORE)) as core:
        if baseline:
            prior, trace, _ = capture(baseline, fx, out, caller, "baseline", NAMES, oracle)
            failures = Counter((n, code) for (n, x), (v, code) in prior.items()
                               if (v, code) != (oracle[n][INPUTS.index(x)], 0))
            legacy = {f"{i:08X}": hits for i, hits in enumerate((15, 15, 10, 15, 10, 20), 0x23)}
            require(failures == {("DayLimit", 6): 4, ("DateLimit", 6): 4, ("Recover", 6): 5} and
                    Counter(row[3] for row in trace if row[2] == "100D9") == legacy, "wrong NY16 baseline")
            _, trace, frames = capture(baseline, [], out, caller, "baseline-empty", NAMES, oracle)
            legacy.update({"00000003": 15, "0000000A": 15, "0000001A": 20})
            require(not frames and Counter(r[3] for r in trace if r[2] == "100D9" and r[3] in legacy) == legacy,
                    "missing legacy date calls")

        def positive(label, deps):
            values, trace, frames = capture(hosts, deps, out, caller, label, NAMES, oracle)
            require(all(values[n, x] == (value, 0) for n in NAMES for x, value in zip(INPUTS, oracle[n])),
                    "wrong date result")
            verify_frames(frames, trace, client, stamp, core)
            return trace, frames

        def reject(label, deps, names, status):
            values, trace, frames = capture(hosts, deps, out, caller, label, names, oracle)
            require(not trace and not frames and all(code == status for _, code in values.values()),
                    label + " should fail before dispatch")

        initial = positive("forward", fx)
        reject("missing-core", fx[:1], NAMES, 5)
        reject("missing-runtime", fx[1:], NAMES, 5)
        reject("empty", [], NAMES, 5)
        reject("duplicate", [*fx, fx[1]], ("Ticks",), 5)
        changed = out / "invalid-calendar.dll"
        try:
            for label, name, data, status in mutations(core, fx[1].read_bytes()):
                changed.write_bytes(data)
                reject(label, [fx[0], changed], (name,), status)
        finally:
            changed.unlink(missing_ok=True)
        require(digest(caller) == stamp and all(digest(p) == IMAGES[p.name] for p in fx), "original images changed")
        require(positive("reverse", fx[::-1]) == initial, "changed events after rejection or reverse loading")
        print("PASS 405 rejected inputs and reverse-order recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("--hosts", "--runtime", "--out"):
        parser.add_argument(flag, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("DateUnits.cs"))
    parser.add_argument("--baseline", type=Path)
    options = parser.parse_args()
    verify(options.hosts, options.runtime, options.out, options.source, options.baseline)
