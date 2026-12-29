"""TASK-042. Original .NET 10.0.14 DateTimeOffset tick construction and Unix time factories."""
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


NAMES = ("OffsetMinutes", "UtcLow", "UtcHigh", "InPlace", "Edge", "Precision", "Range", "InvalidTicks",
         "InvalidUtc", "Seconds", "Millis", "BadSeconds", "BadMillis")
TICKS, SECONDS, MILLIS = 0x1160, 0x1196, 0x1197
RANGE = 0x2463
FAILURES = {"Precision": 0x11CE, "Range": 0x11CF, "InvalidTicks": 0x10B3, "InvalidUtc": 0x11D0}
RESOURCES = {0x11CE: 0x20FC, 0x11CF: 0x20FB, 0x10B3: 0x2141, 0x11D0: 0x2124}


def roots():
    for name in NAMES:
        for x in INPUTS:
            if name in FAILURES:
                yield name, "Attempt", TICKS, "28", None
                yield name, "Attempt", TICKS, "73", FAILURES[name] if x else None
            elif name in ("Edge", "InPlace"):
                yield name, name, TICKS, "28", None
            elif name in ("OffsetMinutes", "UtcLow", "UtcHigh"):
                yield name, "Make", TICKS, "73", None
            else:
                rid = SECONDS if name.endswith("Seconds") else MILLIS
                yield name, "Unix", rid, "28", RANGE if name.startswith("Bad") and x else None


def path(rid, fault):
    if rid != TICKS:
        return [RANGE, 0x216B] if fault else [0x10AE, 0x10AD, 0x115F]
    # ValidateOffset must run before the wall-clock constructor. ValidateDate
    # rejects a UTC overflow before the two private field stores can run.
    calls = [0x11BB, 0x251F, 0x251F]
    if fault not in (0x11CE, 0x11CF):
        calls.append(0x10AC)
        if fault != 0x10B3:
            calls.extend((0x11BC, 0x1105, 0x251F))
    return calls + ([fault, RESOURCES[fault]] if fault else [0x10AE, 0x10AD, 0x115F])


def slots(client, core):
    refs = {}
    for i in range(1, client.counts[1] + 1):
        if client.string(client.row(1, i)[1]) in ("DateTimeOffset", "TimeSpan"):
            refs[type_ref(client, i)] = i
    require(len(refs) == 2 and max(refs.values()) < 0x20, "unexpected caller TypeRefs")
    result = {}
    for name, i in refs.items():
        local = next(j for j in range(1, core.counts[2] + 1) if core.type_name(j) == name)
        require(0x20 <= local < 0x1000, "wrong TypeDefOrRef width")
        result[b"\x11" + (0x8000 | local << 2).to_bytes(2, "big")] = bytes((0x11, (i << 2) | 1))
    return result


def check(frames, trace, client, sha, core):
    remap = slots(client, core)
    dispatch, counts = [], Counter()
    selected = [f for f in frames if f.row[6] in ("06001160", "06001196", "06001197")]
    for frame, (name, owner, rid, op, fault) in zip(selected, roots(), strict=True):
        entry, source, caller, site, operand, target, token, full = frame.row
        method = core.method(token)
        parent = client.method(caller).full_name
        require(entry == "Entry::" + name and parent == "Entry::" + owner and source == sha and target == CORE and
                token == f"06{rid:06X}" and method.ordinary_il() and method.full_name == full and
                frame.outcome == ("unwind" if fault else "return"), str(frame.row))
        require(root_site(client, caller, site, operand, method, remap) == op, "unexpected construction opcode")
        dispatch.extend(([parent, site, op, operand, entry, caller],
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
            if via == "2B000269":
                method, instantiation = core.row(43, 0x269)
                require(child == "06002463" and method == RANGE << 1 and
                        core.blob(instantiation) == b"\x0a\x01\x0a", "wrong range MethodSpec")
            else:
                require(via == child, "unexpected indirect edge")
            require(root == entry and src == dst == CORE and body.ordinary_il() and
                    label == body.full_name and code[:2] in ("28", "73") and reference[0] == body.name,
                    "unexpected implementation call " + str(event))
            (calls if event.event == "enter" else services).append(int(child[2:], 16))
        require(calls == path(rid, fault) and thrown == ([fault] if fault else []), "constructor path changed")
        expected = [0x1F56, 0x0C8A if fault == 0x11CE else 0x0CA0] if fault else []
        if fault == RANGE:
            expected = [0x1F56, 0x1F58, 0x0CA2]
        require(services == expected, "unexpected service outside resources and exception creation")
    sites = {(row[0], row[1]) for row in dispatch}
    require([row for row in trace if (row[0], row[1]) in sites] == dispatch, "constructor dispatch mismatch")
    require(counts == {"enter": 727, "return": 663, "unwind": 64, "service": 56, "throw": 24},
            "unexpected construction event counts")
    native = Counter((row[0], row[2], row[3]) for row in trace if 0x10000 <= int(row[2], 16) < 0x20000)
    require(native == {("Entry::Attempt", "10089", "0000000A"): 20, ("Entry::Attempt", "10089", "0000000B"): 12,
                       ("Entry::Unix", "10089", "0000000A"): 8, ("Entry::Unix", "10089", "0000000B"): 8},
            "unexpected native handling outside exception observation")
    print(f"PASS {len(selected)} construction roots, {counts['enter']} IL entries, {counts['throw']} throws")


def caller_changes(client, dll, core):
    data = dll.read_bytes()
    remap = slots(client, core)
    named = remap[bytes.fromhex("118468")]
    span = remap[bytes.fromhex("1187a4")]
    for label, name, signature, replacement in (
        ("wrong-duration", "InPlace", b"\x20\x02\x01\x0a" + span, b"\x20\x02\x01\x0a" + named),
        ("wrong-factory-result", "Millis", b"\x00\x01" + named + b"\x0a", b"\x00\x01" + span + b"\x0a"),
    ):
        require(data.count(signature) == 1, "ambiguous caller signature")
        yield label, name, data.replace(signature, replacement)


def changes(core, library):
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

    start = core.offset(core.method("06001196").rva)
    token = core.u32(start + 8)
    require(data[start] & 3 == 3 and token >> 24 == 17, "wrong Unix factory header")
    for label, name, status, at, replacement in (
        ("wrong-this", "InPlace", 3, il(TICKS, "020428bb110006"), "03"),
        ("private-newobj", "Edge", 5, il(TICKS, "285f110006"), "73"),
        ("wrong-day-ctor", "OffsetMinutes", 5, il(TICKS, "73ac100006") + 1, "ad100006"),
        ("missing-field", "InPlace", 3, il(0x115F, "02047d02040004"), "00" * 7),
        ("repeated-field", "InPlace", 3, il(0x115F, "02037d03040004"), "02047d02040004"),
        ("foreign-field", "Edge", 5, il(0x115F, "7d02040004") + 1, "f5030004"),
        ("bad-signed-local", "Seconds", 5, blob(core.row(17, token & 0xFFFFFF)[0], "07010a") + 2, "0b"),
        ("wrong-instantiation", "BadMillis", 5, blob(core.row(43, 0x269)[1], "0a010a") + 2, "0b"),
        ("wrong-box-type", "BadSeconds", 5, il(RANGE, "038c2b00001b") + 2, "2c00001b"),
        ("wrong-box-slot", "BadSeconds", 3, il(RANGE, "038c2b00001b"), "02"),
        ("factory-budget", "Seconds", 7, start + 2, "ffff"),
    ):
        replacement = bytes.fromhex(replacement)
        require(data[at:at + len(replacement)] != replacement, "empty variant")
        yield label, name, status, data[:at] + replacement + data[at + len(replacement):]


def verify(hosts, runtime, out, source, baseline):
    out.mkdir(parents=True)
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "unknown framework")
    caller, oracle = reference(out, "OffsetConstruction", source.read_text(encoding="utf-8"), NAMES)
    sha = digest(caller)
    print("OffsetConstruction.dll", sha)
    require(oracle["Precision"] == [0, 3, 3, 3, 3] and oracle["Range"] == [0, 1, 1, 1, 1] and
            oracle["InvalidTicks"] == [0, 2, 2, 2, 2] and oracle["InvalidUtc"] == [0, 1, 1, 1, 1] and
            oracle["BadSeconds"] == oracle["BadMillis"] == [1, 2, 2, 2, 2], "unexpected reference exception")
    with closing(Image(caller, sha)) as client, closing(Image(fx[1], CORE)) as core:
        if baseline:
            prior, trace, _ = capture(baseline, fx, out, caller, "prior", NAMES, oracle)
            failed = {(name, x): pair for (name, x), pair in prior.items()
                      if pair != (oracle[name][INPUTS.index(x)], 0)}
            missed = ("InvalidTicks", "BadSeconds", "BadMillis")
            require(failed == {(name, x): (-3, 0) for name in missed for x in INPUTS if x} and
                    sum(row[2] == "100D9" for row in trace) == 85, "unexpected pre-construction baseline")

        def positive(label, deps):
            values, trace, frames = capture(hosts, deps, out, caller, label, NAMES, oracle)
            require(all(values[name, x] == (v, 0) for name in NAMES for x, v in zip(INPUTS, oracle[name])),
                    "unexpected constructed value or exception")
            check(frames, trace, client, sha, core)
            return trace, frames

        def reject(label, deps, name, status, image=caller):
            values, trace, frames = capture(hosts, deps, out, image, label, (name,), oracle)
            require(not trace and not frames and all(code == status for _, code in values.values()),
                    label + " should fail before dispatch")

        initial = positive("forward", fx)
        reject("missing", fx[:1], "OffsetMinutes", 5)
        reject("duplicate", [*fx, fx[1]], "Millis", 5)
        changed = out / "invalid-construction.dll"
        try:
            for label, name, data in caller_changes(client, caller, core):
                changed.write_bytes(data)
                reject(label, fx, name, 5, changed)
            for label, name, status, data in changes(core, fx[1]):
                changed.write_bytes(data)
                reject(label, [fx[0], changed], name, status)
        finally:
            changed.unlink(missing_ok=True)
        require(digest(caller) == sha and all(digest(p) == IMAGES[p.name] for p in fx), "original images changed")
        require(positive("reverse", fx[::-1]) == initial, "changed events after rejection or reverse loading")
        print("PASS 75 rejected rows and reverse-order recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("--hosts", "--runtime", "--out"):
        parser.add_argument(flag, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("OffsetConstruction.cs"))
    parser.add_argument("--baseline", type=Path)
    options = parser.parse_args()
    verify(options.hosts, options.runtime, options.out, options.source, options.baseline)
