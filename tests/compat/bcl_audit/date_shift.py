"""TASK-042. Exercise date shifts and the original .NET 10.0.14 calendar helpers.

Run with --hosts HOSTS --runtime FX --out NEW, using --source PATH for an external DateShift.cs.
An optional --baseline HOSTS checks the NY11 reference pair before testing the supplied hosts.
"""
import argparse
from collections import Counter
from contextlib import closing
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from list_add_linked import reference
from migration import require
from joint_pe import Image


# MethodDef RIDs refer to the hash-pinned CoreLib, never to the caller.
MIN, MAX, NEW, FROM, DAY = 0x105F, 0x1060, 0x1061, 0x1063, 0x1069
DAYS, MONTHS, YEARS, PARTS = 0x106A, 0x106B, 0x106C, 0x1073
AT, SPAN, STAMP = 0x10AF, 0x2551, (0x1105, 0x10FD)
ADD, MONTH, SHIFT, YEAR = 0x10CE, 0x10D5, 0x10D8, 0x10DA
LENGTH, EDGE = 0x09E2, -1
ROOTS = {
    "Original": (FROM, DAY),
    "Days": (NEW, DAYS, DAY),
    "Months": (NEW, MONTHS, DAY),
    "Years": (NEW, YEARS, DAY),
    "Centuries": (NEW, YEARS, DAY),
    "Rollover": (NEW, MONTHS, DAYS, DAY),
    "NearLimit": (EDGE, MONTHS, YEARS, DAY),
    "InvalidDay": (EDGE, DAYS, DAY),
    "InvalidMonth": (EDGE, MONTHS, DAY),
    "InvalidYear": (EDGE, YEARS, DAY),
    "Combine": (NEW, YEARS, 0x24C5, 0x1075, *STAMP),
    "MonthTicks": (AT, MONTH, *STAMP),
    "YearTicks": (AT, YEAR, *STAMP),
    "TickShift": (AT, SHIFT, *STAMP),
    "ClockShift": (AT, SPAN, ADD, *STAMP),
    "ClockBack": (AT, SPAN, 0x1115, *STAMP),
    "Elapsed": (AT, AT, SHIFT, 0x1114, 0x251F),
    "Plus": (AT, SPAN, 0x112E, *STAMP),
    "Minus": (AT, SPAN, 0x112F, *STAMP),
    "Difference": (AT, SHIFT, AT, 0x1130, 0x251F),
    "CrossMidnight": (AT, SHIFT, 0x1076, DAY),
    "ClockOnly": (AT, SHIFT, 0x24E3, 0x24CD),
    "InvalidTicks": (AT, SHIFT, *STAMP),
    "InvalidSpan": (AT, SPAN, 0x112F, *STAMP),
    "Parts": (NEW, MONTHS, PARTS),
    "Aliased": (NEW, YEARS, PARTS),
    "MonthLimit": (AT, MONTH, *STAMP),
    "YearLimit": (AT, YEAR, *STAMP),
    "DurationLimit": (AT, SPAN, ADD, *STAMP),
    "Epoch": (FROM, YEARS, PARTS),
}
NAMES = tuple(ROOTS)
UNWINDS = {
    "InvalidDay": DAYS, "InvalidMonth": MONTHS, "InvalidYear": YEARS,
    "InvalidTicks": SHIFT, "InvalidSpan": 0x112F, "MonthLimit": MONTH,
    "YearLimit": YEAR, "DurationLimit": ADD,
}


def expected():
    for name, sequence in ROOTS.items():
        for x in INPUTS:
            invalid = abs(x) > 1 if name == "DurationLimit" else x != 0
            for rid in sequence:
                if rid == EDGE:
                    rid = MIN if x < 0 else MAX
                if invalid and rid == UNWINDS.get(name):
                    yield name, rid, "unwind"
                    yield name, LENGTH, "return"
                    break
                yield name, rid, "return"


def type_ref(client, rid):
    scope, name, namespace = client.row(1, rid)
    require(scope & 3 == 2 and client.string(client.row(35, scope >> 2)[6]) == "System.Runtime" and
            client.string(namespace) == "System", "wrong reference scope")
    return "System." + client.string(name)


def root_site(client, caller, label, operand, target, remap):
    code = bytes.fromhex(client.site(caller, label, operand)[0])
    require(operand.startswith("0A"), "expected an application MemberRef")
    parent, name, blob = client.row(10, int(operand[2:], 16))
    require(parent & 7 == 1 and type_ref(client, parent >> 3) == target.owner, "wrong declaring type")
    signature = target.signature
    for definition, reference in remap.items():
        signature = signature.replace(definition, reference)
    require(client.string(name) == target.name and client.blob(blob) == signature, "wrong date overload")
    opcodes = (0x28, 0x73) if target.name == ".ctor" else (0x6F,) if target.owner == "System.String" else (0x28,)
    require(code[0] in opcodes, "wrong call instruction")
    return f"{code[0]:02X}"


# (caller MethodDef RID, IL offset, resolved MethodDef RID) and execution count.
CALLS = {
    (0x064C, 10, 0x2A7F): 87, (0x105C, 2, 0x1105): 97, (0x105D, 17, 0x10AE): 75,
    (0x105F, 1, 0x105E): 8, (0x1060, 5, 0x105E): 12, (0x1061, 4, 0x10B9): 40,
    (0x1061, 9, 0x105C): 40, (0x1063, 15, 0x105E): 10, (0x106A, 16, 0x10A3): 4,
    (0x106A, 21, 0x105E): 11, (0x106B, 1, 0x105D): 25, (0x106B, 10, 0x10D5): 25,
    (0x106B, 15, 0x105C): 21, (0x106B, 20, 0x105E): 21, (0x106C, 1, 0x105D): 35,
    (0x106C, 10, 0x10DA): 35, (0x106C, 15, 0x105C): 31, (0x106C, 20, 0x105E): 31,
    (0x1073, 1, 0x105D): 15, (0x1073, 12, 0x10F2): 15, (0x1074, 19, 0x24CD): 5,
    (0x1074, 25, 0x10AE): 5, (0x1075, 2, 0x1074): 5, (0x1075, 8, 0x10EF): 5,
    (0x1076, 1, 0x105C): 5, (0x1076, 6, 0x105E): 5, (0x10A3, 5, 0x2137): 4,
    (0x10AE, 1, 0x10AD): 80, (0x10B7, 32, 0x213F): 18, (0x10B9, 4, 0x10DF): 40,
    (0x10CE, 7, 0x10D8): 10, (0x10D5, 7, 0x10D6): 35, (0x10D6, 21, 0x2140): 4,
    (0x10D6, 40, 0x10F2): 31, (0x10D6, 106, 0x10B7): 4, (0x10D6, 112, 0x110A): 27,
    (0x10D6, 119, 0x10A8): 17, (0x10D6, 126, 0x10A9): 10, (0x10D6, 139, 0x1CD9): 27,
    (0x10D6, 151, 0x1CD9): 27, (0x10D6, 173, 0x10E0): 27, (0x10D6, 199, 0x10CC): 27,
    (0x10D6, 217, 0x10CD): 27, (0x10D6, 223, 0x10AD): 27, (0x10D8, 1, 0x1105): 40,
    (0x10D8, 21, 0x10B7): 6, (0x10D8, 27, 0x10CD): 34, (0x10D8, 33, 0x10AD): 34,
    (0x10DA, 7, 0x10DB): 45, (0x10DB, 21, 0x2143): 4, (0x10DB, 40, 0x10F2): 41,
    (0x10DB, 62, 0x10B7): 4, (0x10DB, 68, 0x10E0): 37, (0x10DB, 86, 0x110A): 37,
    (0x10DB, 95, 0x10A9): 7, (0x10DB, 106, 0x1CD9): 7, (0x10DB, 136, 0x10A8): 30,
    (0x10DB, 147, 0x1CD9): 30, (0x10DB, 178, 0x10CC): 37, (0x10DB, 196, 0x10CD): 37,
    (0x10DB, 202, 0x10AD): 37, (0x10DF, 31, 0x8133): 40, (0x10DF, 43, 0x110A): 40,
    (0x10DF, 57, 0x10A9): 40, (0x10DF, 67, 0x1CD9): 40, (0x10DF, 78, 0x1CD9): 40,
    (0x10DF, 93, 0x10E0): 40, (0x10DF, 103, 0x1CD9): 40, (0x10EF, 11, 0x10CC): 5,
    (0x10EF, 22, 0x10AD): 5, (0x10F2, 9, 0x10F3): 87, (0x10F3, 35, 0x064C): 87,
    (0x10F3, 61, 0x063A): 87, (0x1106, 1, 0x10CC): 5, (0x1106, 16, 0x251A): 5,
    (0x1114, 1, 0x1105): 5, (0x1114, 8, 0x1105): 5, (0x1114, 14, 0x251A): 5,
    (0x1115, 1, 0x1105): 5, (0x1115, 32, 0x10CD): 5, (0x1115, 38, 0x10AD): 5,
    (0x112E, 2, 0x1105): 5, (0x112E, 34, 0x10CD): 5, (0x112E, 40, 0x10AD): 5,
    (0x112F, 2, 0x1105): 10, (0x112F, 27, 0x10B7): 4, (0x112F, 34, 0x10CD): 6,
    (0x112F, 40, 0x10AD): 6, (0x1130, 2, 0x1105): 5, (0x1130, 9, 0x1105): 5,
    (0x1130, 15, 0x251A): 5, (0x24E3, 2, 0x1106): 5, (0x24E3, 10, 0x251F): 5,
    (0x24E3, 15, 0x24C6): 5, (0x2551, 1, 0x251A): 30,
}
SERVICES = {
    (0x10A3, 10, 0x0CA0): 4, (0x10A8, 5, 0x812F): 47, (0x10A9, 5, 0x812F): 57,
    (0x10B7, 37, 0x0CA0): 18, (0x10D6, 26, 0x0CA0): 4, (0x10DB, 26, 0x0CA0): 4,
    (0x1CD9, 22, 0x8364): 211, (0x2137, 5, 0x1F56): 4, (0x213F, 5, 0x1F56): 18,
    (0x2140, 5, 0x1F56): 4, (0x2143, 5, 0x1F56): 4,
}


def verify_frames(frames, trace, client, caller_hash, core):
    remap = {}
    for rid in range(1, client.counts[1] + 1):
        name = client.string(client.row(1, rid)[1])
        if name not in ("DateOnly", "TimeOnly", "DateTime", "TimeSpan", "DateTimeKind"):
            continue
        owner = type_ref(client, rid)
        local = next(i for i in range(1, core.counts[2] + 1) if core.type_name(i) == owner)
        require(0x20 <= local < 0x1000 and rid < 0x20, "unexpected TypeDefOrRef width")
        remap[b"\x11" + (0x8000 | local << 2).to_bytes(2, "big")] = bytes((0x11, (rid << 2) | 1))
    require(len(remap) == 5, "missing date type reference")
    # Closed generic calls use MemberRef or MethodSpec. Reconcile each with
    # the selected MethodDef and the pinned caller's actual IL operand.
    generic = {"0A0000FA": "06002A7F", "0A0000FF": "06001CD9", "2B0000AF": "0600812F",
               "2B000265": "06008133", "2B0004B3": "06008364"}
    calls, services, outcomes, throws = Counter(), Counter(), Counter(), Counter()
    dispatch = []
    for frame, (name, rid, outcome) in zip(frames, expected(), strict=True):
        entry, source, caller, site, operand, target, token, full = frame.row
        method = core.method(token)
        owner = client.method(caller).full_name
        helper = {MIN: "Edge", MAX: "Edge", NEW: "Last" if name in ("Months", "Rollover", "Parts") else "Leap",
                  AT: name if name in ("InvalidTicks", "InvalidSpan") else "At",
                  SPAN: name if name == "DurationLimit" else "Delta", STAMP[0]: "Stamp", STAMP[1]: "Stamp"}
        require(entry == "Entry::" + name and owner == "Entry::" + helper.get(rid, name) and
                source == caller_hash and target == CORE and token == f"06{rid:06X}" and
                frame.outcome == outcome and full == method.full_name and method.ordinary_il(), str(frame.row))
        opcode = root_site(client, caller, site, operand, method, remap)
        status = "20000" if outcome == "return" else "20001"
        dispatch.extend(([owner, site, opcode, operand, entry, caller], [full, site, status, token, entry, caller]))
        for event in frame.events():
            outcomes[event.event] += 1
            start, src, parent, loc, via, dst, child, label = event.row
            if event.event == "throw":
                require(core.method(parent).code[int(loc[3:], 16)] == 0x7A, "missing throw instruction")
                throws[int(parent[2:], 16)] += 1
            if event.event not in ("enter", "service") or event.row == frame.row:
                continue
            body = core.method(child)
            code, reference = core.site(parent, loc, via)
            require(start == entry and src == dst == CORE and generic.get(via, via) == child and
                    label == body.full_name and body.ordinary_il() and code[:2] in ("28", "73") and
                    reference[0] == body.name, str(event))
            edges = calls if event.event == "enter" else services
            edges[int(parent[2:], 16), int(loc[3:], 16), int(child[2:], 16)] += 1
    require(calls == CALLS and services == SERVICES, "unexpected calendar edge")
    require(throws == {0x10A3: 4, 0x10B7: 18, 0x10D6: 4, 0x10DB: 4} and
            outcomes == {"enter": 2841, "return": 2763, "unwind": 78, "throw": 30, "service": 375},
            "unexpected exception or service path")
    sites = {(row[0], row[1]) for row in dispatch}
    require([row for row in trace if (row[0], row[1]) in sites or row[2] in ("20000", "20001")] == dispatch,
            "dispatch and frame evidence disagree")
    native = Counter((row[4], row[2], row[3]) for row in trace if 0x10000 <= int(row[2], 16) < 0x20000)
    require(native == {("Entry::" + name, "10089", "0000000A"): 2 if name == "DurationLimit" else 4
                       for name in UNWINDS}, "unexpected fallback outside ParamName")
    print(f"PASS {len(frames)} roots, {outcomes['enter']} IL entries and {outcomes['unwind']} unwinds")


def mutations(core, library):
    data = library.read_bytes()

    def il(rid, hex_code):
        method = core.method(f"06{rid:06X}")
        start = core.offset(method.rva)
        start += 1 if data[start] & 3 == 2 else 4 * (core.u16(start) >> 12)
        pattern = bytes.fromhex(hex_code)
        require(data[start:start + len(method.code)] == method.code and method.code.count(pattern) == 1,
                "unexpected implementation body")
        return start + method.code.index(pattern)

    def local(rid, signature):
        start = core.offset(core.method(f"06{rid:06X}").rva)
        token = core.u32(start + 8)
        require(data[start] & 3 == 3 and token >> 24 == 17, "missing local signature")
        index = core.row(17, token & 0xFFFFFF)[0]
        require(core.blob(index).hex() == signature and len(signature) < 256, "unexpected locals")
        return core.streams["#Blob"][0] + index + 1

    def direction(rid, parameter):
        row = core.row(6, rid)[5] + parameter - 1
        require(core.row(8, row)[:2] == (2, parameter), "missing Out flag")
        start, stride, _ = core.tables[8]
        return start + (row - 1) * stride

    # Keep variants private to NovaCLR. The reference process only sees the
    # unmodified CoreLib already pinned by the entry point.
    for label, name, at, replacement in (
        ("split-out", "Parts", direction(PARTS, 1), "0000"),
        ("forward-out", "Months", direction(0x10F2, 2), "0100"),
        ("static-out", "Years", direction(0x10F3, 4), "0000"),
        ("foreign-date", "Months", il(0x10F2, "7bf5030004") + 1, "cf060004"),
        ("foreign-span", "Plus", il(0x112E, "7bec060004") + 1, "cf060004"),
        ("wrong-address", "Months", il(0x10D6, "120012011202") + 1, "03"),
        ("wrong-table", "Years", local(0x10DB, "070908080808090808151187000109151187000109") + 14, "08"),
        ("wrong-word", "Months", local(0x10F3, "070509090b0909") + 4, "0a"),
        # Compare is now a supported method. Calling it at AddYears(DateTime, Int32)
        # must fail IL type checking. TryParse remains outside the accepted group.
        ("wrong-result", "Years", il(0x10DA, "28db100006") + 1, "dc100006"),
        ("wrong-helper", "Years", il(0x10DA, "28db100006") + 1, "26110006"),
        ("wrong-string", "InvalidTicks", local(0x10B7, "07010e") + 2, "08"),
        ("wrong-receiver", "YearTicks", il(0x10DA, "7117010002") + 1, "15010002"),
        ("wrong-width", "Months", il(0x10F3, "03034a175854") + 2, "4c"),
    ):
        patch = bytes.fromhex(replacement)
        require(data[at:at + len(patch)] != patch, "empty variant")
        yield label, name, data[:at] + patch + data[at + len(patch):]


def verify(hosts, runtime, out, source, baseline):
    out.mkdir(parents=True)
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "unknown framework")
    caller, oracle = reference(out, "DateShift", source.read_text(encoding="utf-8"), NAMES)
    caller_hash = digest(caller)
    print("DateShift.dll", caller_hash)
    with closing(Image(caller, caller_hash)) as client, closing(Image(fx[1], CORE)) as core:
        if baseline:
            prior, trace, _ = capture(baseline, fx, out, caller, "baseline", NAMES, oracle)
            failures = Counter((name, status) for (name, x), (value, status) in prior.items()
                               if (value, status) != (oracle[name][INPUTS.index(x)], 0))
            require(failures == {("Aliased", 0): 5, ("InvalidMonth", 0): 4, ("InvalidTicks", 6): 4,
                                 ("InvalidSpan", 6): 4, ("MonthLimit", 6): 4, ("YearLimit", 6): 4,
                                 ("DurationLimit", 6): 2} and
                    sum(row[2] == "100D9" for row in trace) == 165, "unexpected pre-shift baseline")

        def positive(label, deps):
            values, trace, frames = capture(hosts, deps, out, caller, label, NAMES, oracle)
            require(all(values[name, x] == (v, 0) for name in NAMES for x, v in zip(INPUTS, oracle[name])),
                    "unexpected date result")
            verify_frames(frames, trace, client, caller_hash, core)
            return trace, frames

        def reject(label, deps, name, status):
            values, trace, frames = capture(hosts, deps, out, caller, label, (name,), oracle)
            require(not trace and not frames and all(code == status for _, code in values.values()),
                    label + " should fail before dispatch")

        initial = positive("forward", fx)
        reject("missing", fx[:1], "Months", 5)
        reject("duplicate", [*fx, fx[1]], "Parts", 5)
        changed = out / "invalid-date.dll"
        try:
            for label, entry, data in mutations(core, fx[1]):
                changed.write_bytes(data)
                reject(label, [fx[0], changed], entry, 3 if label in ("wrong-address", "wrong-string", "wrong-result") else 5)
        finally:
            changed.unlink(missing_ok=True)
        require(digest(caller) == caller_hash and all(digest(p) == IMAGES[p.name] for p in fx),
                "original images changed")
        require(positive("reverse", fx[::-1]) == initial, "changed events after rejection or reverse loading")
        print("PASS 75 rejected inputs and reverse-order recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("--hosts", "--runtime", "--out"):
        parser.add_argument(flag, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("DateShift.cs"))
    parser.add_argument("--baseline", type=Path)
    options = parser.parse_args()
    verify(options.hosts, options.runtime, options.out, options.source, options.baseline)
