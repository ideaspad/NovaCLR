"""TASK-042. DateOnly and TimeOnly conversions, equality, comparisons and hash on .NET 10.0.14.

python -B tests/compat/bcl_audit/only_kind.py --hosts HOSTS --runtime FX --out NEW
Supply --source PATH for a separate OnlyKind.cs and --baseline HOSTS for the frozen NY10 pair.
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


# MethodDef RIDs belong to the hash-checked implementation. Include the two
# preparation calls in the expected order for each individual input.
DAY, CLOCK, COMBINE, KIND, LENGTH = 0x1063, 0x24C5, 0x1075, 0x10FD, 0x09E2
ROOTS = {
    "Combine": (DAY, CLOCK, COMBINE, KIND),
    "CombineBits": (DAY, CLOCK, COMBINE, 0x1105),
    "SplitDay": (DAY, CLOCK, COMBINE, 0x1076, 0x1069),
    "SplitClock": (DAY, CLOCK, COMBINE, 0x24E3, 0x24CD),
    "Specify": (DAY, CLOCK, 0x1074, 0x10EF, KIND),
    "InvalidKind": (DAY, CLOCK, COMBINE, KIND),
    "DaySame": (DAY, DAY, 0x1079),
    "ClockSame": (CLOCK, CLOCK, 0x24E8),
    "DayOrder": (DAY, DAY, 0x1077),
    "ClockOrder": (CLOCK, CLOCK, 0x24E6),
    "DayBox": (DAY, DAY, 0x107A),
    "ClockBox": (CLOCK, CLOCK, 0x24E9),
    "DayMiss": (DAY, CLOCK, 0x107A),
    "ClockMiss": (CLOCK, DAY, 0x24E9),
    "DayBoxOrder": (DAY, DAY, 0x1078),
    "ClockBoxOrder": (CLOCK, CLOCK, 0x24E7),
    "DayNull": (DAY, 0x1078),
    "ClockNull": (CLOCK, 0x24E7),
    "DayWrong": (DAY, CLOCK, 0x1078, LENGTH),
    "ClockWrong": (CLOCK, DAY, 0x24E7, LENGTH),
    "Hashes": (DAY, 0x107B, CLOCK, 0x24EA),
    "NullEquals": (DAY, 0x107A, CLOCK, 0x24E9),
    "Retained": (DAY, CLOCK, DAY, 0x1078, CLOCK, 0x24E7, 0x107A, 0x24E9),
}
NAMES = tuple(ROOTS)


def expected():
    for name, sequence in ROOTS.items():
        for value in INPUTS:
            invalid = name == "InvalidKind" and value not in (0, 1, 2)
            for rid in sequence:
                failed = (invalid and rid == COMBINE) or (name in ("DayWrong", "ClockWrong") and
                                                          rid in (0x1078, 0x24E7))
                yield name, LENGTH if invalid and rid == KIND else rid, "unwind" if failed else "return"


# Each edge records the actual caller, its IL offset and the resolved callee.
CALLS = {
    (DAY, 15, 0x105E): 115,
    (COMBINE, 2, 0x1074): 25, (COMBINE, 8, 0x10EF): 25,
    (0x1074, 19, 0x24CD): 30, (0x1074, 25, 0x10AE): 30, (0x10AE, 1, 0x10AD): 30,
    (0x10EF, 11, 0x10CC): 27, (0x10EF, 22, 0x10AD): 27,
    (0x10EF, 4, 0x10B4): 3, (0x10B4, 0, 0x20A8): 3,
    (0x1076, 1, 0x105C): 5, (0x105C, 2, 0x1105): 5, (0x1076, 6, 0x105E): 5,
    (0x24E3, 2, 0x1106): 5, (0x1106, 1, 0x10CC): 5, (0x1106, 16, 0x251A): 5,
    (0x24E3, 10, 0x251F): 5, (0x24E3, 15, 0x24C6): 5,
    (0x1077, 12, 0x27E0): 15, (0x24E6, 12, 0x2871): 15,
    (0x1078, 35, 0x1077): 10, (0x24E7, 35, 0x24E6): 10,
    (0x1078, 22, 0x1FDA): 5, (0x24E7, 22, 0x1FDB): 5,
}
SERVICES = {
    (0x1FDA, 5, 0x1F56): 5, (0x1FDB, 5, 0x1F56): 5, (0x20A8, 5, 0x1F56): 3,
    (0x1078, 27, 0x0C87): 5, (0x24E7, 27, 0x0C87): 5, (0x10B4, 10, 0x0C8A): 3,
}


def type_ref(client, rid):
    scope, name, namespace = client.row(1, rid)
    require(scope & 3 == 2 and client.string(client.row(35, scope >> 2)[6]) == "System.Runtime" and
            client.string(namespace) == "System", "unknown time TypeRef")
    return "System." + client.string(name)


def root_site(client, caller, label, operand, target, remap):
    code = bytes.fromhex(client.site(caller, label, operand)[0])
    require(operand.startswith("0A"), "missing application MemberRef")
    parent, name, blob = client.row(10, int(operand[2:], 16))
    require(parent & 7 == 1, "expected TypeRef parent")
    owner = type_ref(client, parent >> 3)
    if code.startswith(b"\xfe\x16"):
        constraint = int.from_bytes(code[2:6], "little")
        require(owner == "System.Object" and constraint >> 24 == 1 and code[6] == 0x6F and
                target.name in ("Equals", "GetHashCode") and type_ref(client, constraint & 0xffffff) == target.owner,
                "wrong constrained receiver")
        label = f"IL_{int(label[3:], 16) + 6:04X}"
    else:
        opcode = 0x73 if target.name == ".ctor" else 0x6F if target.owner == "System.String" else 0x28
        require(owner == target.owner and code[0] == opcode, "unexpected direct receiver")
    signature = target.signature
    for definition, reference in remap.items():
        signature = signature.replace(definition, reference)
    require(client.string(name) == target.name and client.blob(blob) == signature, "wrong metadata overload")
    return label, f"{code[-5]:02X}"


def verify_frames(frames, trace, client, caller_hash, core):
    # Reconcile named value slots in the two modules, including DateTimeKind.
    remap = {}
    for rid in range(1, client.counts[1] + 1):
        name = client.string(client.row(1, rid)[1])
        if name not in ("DateOnly", "TimeOnly", "DateTime", "DateTimeKind"):
            continue
        owner = type_ref(client, rid)
        local = next(i for i in range(1, core.counts[2] + 1) if core.type_name(i) == owner)
        require(0x20 <= local < 0x1000 and rid < 0x20, "unexpected TypeDefOrRef width")
        remap[b"\x11" + (0x8000 | local << 2).to_bytes(2, "big")] = bytes((0x11, (rid << 2) | 1))
    require(len(remap) == 4, "missing value reference")
    calls, services, outcomes = Counter(), Counter(), Counter()
    dispatch = []
    for frame, (name, rid, outcome) in zip(frames, expected(), strict=True):
        entry, source, caller, site, operand, target, token, full = frame.row
        method = core.method(token)
        owner = client.method(caller).full_name
        expected_owner = "Day" if rid == DAY else "Clock" if rid == CLOCK else name
        require(entry == "Entry::" + name and owner == "Entry::" + expected_owner and
                source == caller_hash and target == CORE and token == f"06{rid:06X}" and
                frame.outcome == outcome and full == method.full_name and method.ordinary_il(), str(frame.row))
        raw, opcode = root_site(client, caller, site, operand, method, remap)
        status = "20000" if outcome == "return" else "20001"
        dispatch.extend(([owner, raw, opcode, operand, entry, caller], [full, site, status, token, entry, caller]))
        for event in frame.events():
            outcomes[event.event] += 1
            if event.event not in ("enter", "service") or event.row == frame.row:
                continue
            start, src, parent, loc, via, dst, child, label = event.row
            body = core.method(child)
            require(start == entry and src == dst == CORE and via == child and label == body.full_name and
                    body.ordinary_il() and core.site(parent, loc, via)[0][:2] in ("28", "73"), str(event))
            edges = calls if event.event == "enter" else services
            edges[int(parent[2:], 16), int(loc[3:], 16), int(child[2:], 16)] += 1
    require(calls == CALLS and services == SERVICES, "unexpected nested IL or service")
    require(outcomes == {"enter": 840, "return": 821, "unwind": 19, "throw": 13, "service": 26},
            "unexpected exception flow")
    sites = {(row[0], row[1]) for row in dispatch}
    require([row for row in trace if (row[0], row[1]) in sites or row[2] in ("20000", "20001")] == dispatch,
            "dispatch and frame evidence disagree")
    native = Counter((row[4], row[2], row[3]) for row in trace if 0x10000 <= int(row[2], 16) < 0x20000)
    require(native == {("Entry::DayWrong", "10048", "00000000"): 5,
                       ("Entry::ClockWrong", "10048", "00000000"): 5,
                       ("Entry::InvalidKind", "10089", "0000000A"): 3}, "unexpected native fallback")
    print(f"PASS {len(frames)} roots, {outcomes['enter']} IL entries, {outcomes['unwind']} unwinds")


def mutations(client, core, caller, library):
    data = library.read_bytes()
    def il(rid, match):
        method = core.method(f"06{rid:06X}")
        pos = core.offset(method.rva)
        start = pos + (1 if data[pos] & 3 == 2 else 4 * (core.u16(pos) >> 12))
        pattern = bytes.fromhex(match)
        require(data[start:start + len(method.code)] == method.code and method.code.count(pattern) == 1,
                "unexpected framework IL")
        return start + method.code.index(pattern)

    table, stride, _ = core.tables[6]
    flags = table + (0x24EA - 1) * stride + 6
    require(data[flags:flags + 2] == b"\xc6\x00", "missing clock hash override")
    for label, entry, location, value in (
        ("day-field", "DayOrder", il(0x1077, "7cee030004") + 1, "cf060004"),
        ("clock-reader", "ClockOrder", il(0x24E6, "71280006"), "ec160006"),
        ("foreign-unbox", "DayBox", il(0x107A, "a515010002") + 1, "e6010002"),
        ("foreign-isinst", "ClockBox", il(0x24E9, "75e6010002") + 1, "15010002"),
        ("new-slot", "Hashes", flags, "c601"),
        ("wrong-clock", "Combine", il(0x1075, "74100006"), "75100006"),
    ):
        payload = bytes.fromhex(value)
        yield label, entry, True, data[:location] + payload + data[location + len(payload):]

    image = caller.read_bytes()
    indices = {client.string(client.row(1, rid)[1]): rid for rid in range(1, client.counts[1] + 1)}
    def token(name):
        return (0x01000000 | indices[name]).to_bytes(4, "little")

    hashes = next(m for rid in range(1, client.counts[6] + 1)
                  if (m := client.method(f"06{rid:06X}")).full_name == "Entry::Hashes")
    prefix = b"\xfe\x16" + token("DateOnly")
    require(hashes.code.count(prefix) == 1 and image.count(hashes.code) == 1, "missing constrained hash")
    pos = image.index(hashes.code) + hashes.code.index(prefix) + 2
    yield "wrong-constraint", "Hashes", False, image[:pos] + token("TimeOnly") + image[pos + 4:]

    def named(name):
        return bytes((0x11, (indices[name] << 2) | 1))

    signature = b"\x20\x02" + named("DateTime") + named("TimeOnly") + named("DateTimeKind")
    require(image.count(signature) == 1, "ambiguous kind overload")
    pos = image.index(signature) + len(signature) - 2
    yield "wrong-kind", "Combine", False, image[:pos] + named("DateTime") + image[pos + 2:]


def verify(hosts, runtime, out, source, baseline):
    out.mkdir(parents=True)
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "unknown framework")
    caller, oracle = reference(out, "OnlyKind", source.read_text(encoding="utf-8"), NAMES)
    caller_hash = digest(caller)
    print("OnlyKind.dll", caller_hash)
    with closing(Image(caller, caller_hash)) as client, closing(Image(fx[1], CORE)) as core:
        if baseline:
            prior, trace, _ = capture(baseline, fx, out, caller, "baseline", NAMES, oracle)
            failures = Counter((name, status) for (name, x), (value, status) in prior.items()
                               if (value, status) != (oracle[name][INPUTS.index(x)], 0))
            require(failures == {("InvalidKind", 6): 3, ("DayWrong", 0): 5, ("ClockWrong", 0): 5} and
                    sum(row[2] == "100D9" for row in trace) == 140, "unexpected NY10 baseline")

        def positive(label, deps):
            values, trace, frames = capture(hosts, deps, out, caller, label, NAMES, oracle)
            require(all(values[name, x] == (v, 0) for name in NAMES for x, v in zip(INPUTS, oracle[name])),
                    "unexpected implementation result")
            verify_frames(frames, trace, client, caller_hash, core)
            return trace, frames

        def reject(label, deps, app, name, status):
            values, trace, frames = capture(hosts, deps, out, app, label, (name,), oracle)
            require(not trace and not frames and all(code == status for _, code in values.values()),
                    label + " should fail before dispatch")

        initial = positive("forward", fx)
        reject("missing", fx[:1], caller, "Hashes", 5)
        reject("duplicate", [*fx, fx[1]], caller, "Combine", 5)
        # The reference process never loads the private variants.
        changed = out / "invalid-only.dll"
        try:
            for label, entry, framework, data in mutations(client, core, caller, fx[1]):
                changed.write_bytes(data)
                status = 3 if label in ("clock-reader", "wrong-clock", "wrong-constraint") else 5
                reject(label, [fx[0], changed] if framework else fx, caller if framework else changed, entry, status)
        finally:
            changed.unlink(missing_ok=True)
        require(digest(caller) == caller_hash and all(digest(p) == IMAGES[p.name] for p in fx),
                "original images changed")
        require(positive("reverse", fx[::-1]) == initial, "changed trace after rejection or reverse loading")
        print("PASS 50 rejected inputs and reverse-order recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("--hosts", "--runtime", "--out"):
        parser.add_argument(flag, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("OnlyKind.cs"))
    parser.add_argument("--baseline", type=Path)
    options = parser.parse_args()
    verify(options.hosts, options.runtime, options.out, options.source, options.baseline)
