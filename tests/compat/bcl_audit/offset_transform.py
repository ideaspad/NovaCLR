"""TASK-042. Verify original .NET 10.0.14 DateTimeOffset transformations and fault priority."""
import argparse
from collections import Counter
from contextlib import closing
from pathlib import Path

from date_shift import root_site, type_ref
from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from list_add_linked import reference
from migration import require
from joint_pe import Image


NAMES = ("Offset", "WallLow", "WallHigh", "Seconds", "Millis", "Utc", "Kind", "RoundTrip",
         "EdgeIn", "Precision", "Range", "EdgeOut")
# These MethodDefs are only for the hash-pinned Windows x64 CoreLib.
OFFSET, UTC = 0x1170, 0x11B2
CREATE, CHECK, DATE, NEW = 0x1161, 0x11BB, 0x11BC, 0x115F
FAULTS = {"Precision": 0x11CE, "Range": 0x11CF, "EdgeOut": 0x10B7}


def roots():
    for name in NAMES:
        for x in INPUTS:
            if name in FAULTS:
                yield name, "Attempt", OFFSET, FAULTS[name] if x else None
            elif name == "RoundTrip":
                yield name, name, OFFSET, None
                yield name, name, OFFSET, None
            elif name == "EdgeIn":
                yield name, name, OFFSET, None
            elif name != "Utc":
                yield name, "Shift", OFFSET, None
            if name in ("Millis", "Kind", "Utc"):
                yield name, name, UTC, None


def mapping(client, core):
    refs = {}
    for i in range(1, client.counts[1] + 1):
        if client.string(client.row(1, i)[1]) in ("DateTimeOffset", "DateTime", "TimeSpan"):
            refs[type_ref(client, i)] = i
    require(len(refs) == 3 and max(refs.values()) < 0x20, "unexpected caller TypeRefs")
    remap = {}
    for name, i in refs.items():
        local = next(j for j in range(1, core.counts[2] + 1) if core.type_name(j) == name)
        require(0x20 <= local < 0x1000, "unexpected TypeDefOrRef width")
        remap[b"\x11" + (0x8000 | local << 2).to_bytes(2, "big")] = bytes((0x11, (i << 2) | 1))
    return remap


def invalid_framework(core, library):
    data = library.read_bytes()

    def il(rid, expected):
        method = core.method(f"06{rid:06X}")
        start = core.offset(method.rva)
        start += 1 if data[start] & 3 == 2 else 4 * (core.u16(start) >> 12)
        pattern = bytes.fromhex(expected)
        require(data[start:start + len(method.code)] == method.code and method.code.count(pattern) == 1,
                "unexpected implementation body")
        return start + method.code.index(pattern)

    def blob(index, expected):
        require(core.blob(index).hex() == expected and len(expected) < 256, "unexpected signature")
        return core.streams["#Blob"][0] + index + 1

    check = core.offset(core.method(f"06{CHECK:06X}").rva)
    token = core.u32(check + 8)
    require(data[check] & 3 == 3 and core.u16(check + 2) == 3 and token >> 24 == 17, "invalid validator")
    for label, name, status, at, replacement in (
        ("foreign-date", "Utc", 3, il(UTC, "7b02040004") + 1, "f5030004"),
        ("minutes-for-date", "Offset", 3, il(OFFSET, "7b02040004") + 1, "03040004"),
        ("address-for-date", "Utc", 3, il(UTC, "7b02040004"), "7c"),
        ("time-for-date", "Offset", 5, blob(core.row(6, CREATE)[4], "000211846811845c1187a4") + 6, "87a4"),
        ("wrong-factory", "Offset", 3, il(OFFSET, "2861110006") + 1, "bc110006"),
        ("unsigned-local", "Range", 5, blob(core.row(17, token & 0xFFFFFF)[0], "07010a") + 2, "0b"),
        ("validator-budget", "Range", 7, check + 2, "ffff"),
    ):
        patch = bytes.fromhex(replacement)
        require(data[at:at + len(patch)] != patch, "empty variant")
        yield label, name, status, data[:at] + patch + data[at + len(patch):]


def invalid_caller(client, caller):
    data = caller.read_bytes()
    refs = {client.string(client.row(1, i)[1]): i for i in range(1, client.counts[1] + 1)}

    def slot(name):
        rid = refs[name]
        require(type_ref(client, rid) == "System." + name and rid < 0x20, "missing TypeRef")
        return bytes((0x11, (rid << 2) | 1))

    def change(signature, index):
        require(data.count(signature) == 1, "ambiguous signature")
        at = data.index(signature) + index
        return data[:at] + slot("DateTime") + data[at + 2:]

    offset = b"\x20\x01" + slot("DateTimeOffset") + slot("TimeSpan")
    yield "wrong-span", "Offset", change(offset, 4)
    yield "wrong-result", "Offset", change(offset, 2)
    yield "wrong-utc", "Utc", change(b"\x20\x00" + slot("DateTimeOffset"), 2)


def edges(rid, fault):
    if rid == UTC:
        return [NEW]
    path = [0x112E, 0x1105]  # DateTime.op_Addition reads ticks before the offset checks.
    if fault == FAULTS["EdgeOut"]:
        return path + [fault, 0x213F]
    path += [0x10CD, 0x10AD, CREATE, CHECK, 0x251F, 0x251F]
    if fault:
        return path + [fault, 0x20FC if fault == FAULTS["Precision"] else 0x20FB]
    return path + [DATE, 0x1105, 0x251F, 0x10AE, 0x10AD, NEW]


def check(frames, trace, client, sha, core):
    remap = mapping(client, core)
    dispatch, counts = [], Counter()
    selected = [f for f in frames if f.row[6] in (f"06{OFFSET:06X}", f"06{UTC:06X}")]
    for frame, (name, owner, rid, fault) in zip(selected, roots(), strict=True):
        entry, source, caller, site, operand, target, token, full = frame.row
        method = core.method(token)
        parent = client.method(caller).full_name
        require(entry == "Entry::" + name and parent == "Entry::" + owner and source == sha and
                target == CORE and token == f"06{rid:06X}" and method.ordinary_il() and
                method.full_name == full and frame.outcome == ("unwind" if fault else "return"), str(frame.row))
        opcode = root_site(client, caller, site, operand, method, remap)
        dispatch.extend(([parent, site, opcode, operand, entry, caller],
                         [full, site, "20001" if fault else "20000", token, entry, caller]))
        calls, services, thrown = [], [], []
        for event in frame.events():
            counts[event.event] += 1
            if event.row == frame.row:
                continue
            root, src, parent, loc, via, dst, child, label = event.row
            if event.event == "throw":
                require(core.method(parent).code[int(loc[3:], 16)] == 0x7A, "missing throw opcode")
                thrown.append(int(parent[2:], 16))
            if event.event not in ("enter", "service"):
                continue
            body = core.method(child)
            code, reference = core.site(parent, loc, via)
            require(root == entry and src == dst == CORE and via == child and body.ordinary_il() and
                    label == body.full_name and code[:2] in ("28", "73") and reference[0] == body.name,
                    "unexpected implementation call " + str(event))
            (calls if event.event == "enter" else services).append(int(child[2:], 16))
        require(calls == edges(rid, fault) and thrown == ([fault] if fault else []), "transform path changed")
        expected = [0x1F56, 0x0C8A if fault == FAULTS["Precision"] else 0x0CA0] if fault else []
        require(services == expected, "unexpected service outside resource lookup and exception creation")
    sites = {(row[0], row[1]) for row in dispatch}
    require([row for row in trace if (row[0], row[1]) in sites] == dispatch, "transform dispatch mismatch")
    require(counts == {"enter": 858, "return": 814, "unwind": 44, "service": 24, "throw": 12},
            "unexpected transformation event counts")
    # Keep the constructor used to prepare inputs separate from the transformation roots.
    constructors = [f for f in frames if f.row[6] == "06001160"]
    require(len(constructors) == 60 and all(f.outcome == "return" and f.row[1] == sha and f.row[5] == CORE and
            f.row[7] == "System.DateTimeOffset::.ctor" for f in constructors), "missing offset construction")
    native = Counter((row[0], row[2], row[3]) for row in trace if 0x10000 <= int(row[2], 16) < 0x20000)
    require(native == {("Entry::Attempt", "10089", "0000000A"): 16, ("Entry::Attempt", "10089", "0000000B"): 8},
            "unexpected native handling")
    print(f"PASS {len(selected)} transform roots, {counts['enter']} IL entries, {counts['throw']} throws")


def verify(hosts, runtime, out, source, baseline):
    out.mkdir(parents=True)
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "unknown framework")
    caller, oracle = reference(out, "OffsetTransform", source.read_text(encoding="utf-8"), NAMES)
    caller_hash = digest(caller)
    print("OffsetTransform.dll", caller_hash)
    require(oracle["Precision"] == [0, 3, 3, 3, 3] and oracle["Range"] == [0, 1, 1, 1, 1] and
            oracle["EdgeOut"] == [0, 2, 2, 2, 2] and oracle["RoundTrip"] == [1] * 5,
            "unexpected reference exception priority or round trip")
    with closing(Image(caller, caller_hash)) as client, closing(Image(fx[1], CORE)) as core:
        if baseline:
            prior, trace, _ = capture(baseline, fx, out, caller, "prior", NAMES, oracle)
            failures = {(name, x): pair for (name, x), pair in prior.items()
                        if pair != (oracle[name][INPUTS.index(x)], 0)}
            require(failures == {("EdgeOut", x): (3 if abs(x) == 1 else 1, 0) for x in INPUTS if x} and
                    sum(row[2] == "100D9" for row in trace) == 135, "unexpected pre-transform baseline")

        def positive(label, deps):
            values, trace, frames = capture(hosts, deps, out, caller, label, NAMES, oracle)
            require(all(values[name, x] == (v, 0) for name in NAMES for x, v in zip(INPUTS, oracle[name])),
                    "unexpected transformed value or exception")
            check(frames, trace, client, caller_hash, core)
            return trace, frames

        def reject(label, deps, name, status, image=caller):
            values, trace, frames = capture(hosts, deps, out, image, label, (name,), oracle)
            require(not trace and not frames and all(code == status for _, code in values.values()),
                    label + " should fail before dispatch")

        initial = positive("forward", fx)
        reject("missing", fx[:1], "Utc", 5)
        reject("duplicate", [*fx, fx[1]], "Offset", 5)
        changed = out / "invalid-offset.dll"
        try:
            for label, name, data in invalid_caller(client, caller):
                changed.write_bytes(data)
                reject(label, fx, name, 5, changed)
            for label, name, status, data in invalid_framework(core, fx[1]):
                changed.write_bytes(data)
                reject(label, [fx[0], changed], name, status)
        finally:
            changed.unlink(missing_ok=True)
        require(digest(caller) == caller_hash and all(digest(p) == IMAGES[p.name] for p in fx),
                "original images changed")
        require(positive("reverse", fx[::-1]) == initial, "changed events after rejection or reverse loading")
        print("PASS reverse-order recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("--hosts", "--runtime", "--out"):
        parser.add_argument(flag, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("OffsetTransform.cs"))
    parser.add_argument("--baseline", type=Path)
    options = parser.parse_args()
    verify(options.hosts, options.runtime, options.out, options.source, options.baseline)
