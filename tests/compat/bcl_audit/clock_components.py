"""Check original clock arithmetic, intervals and component stores in .NET 10.0.14.

python -B tests/compat/bcl_audit/clock_components.py --hosts HOSTS --runtime FX --out NEW
Use --source PATH for an external ClockComponents.cs. The optional --baseline
checks the NY11 host with original Add, before IsBetween and Deconstruct.
"""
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


NAMES = (
    "Days", "SameClock", "Within", "Across", "Empty", "Shifted", "Pair", "Triple",
    "Millis", "Micros", "LastPair", "LastTriple", "LastMillis", "LastMicros", "Forward",
)
CLOCK, SPAN, WRAP = ("Clock", 0x24C5), ("Step", 0x251A), ("Shift", 0x24D1)
PARTS = {"Pair": 0x24DE, "Triple": 0x24DF, "Millis": 0x24E0, "Micros": 0x24E1, "Forward": 0x24E1}
# The edges carry IL offsets in the hash-pinned implementation. Math.DivRem
# calls a closed ValueTuple<Int64,Int64> constructor through a MemberRef.
CHILDREN = {
    0x24D1: ((3, 0x251F), (9, 0x24CF)),
    0x24CF: ((10, 0x064D), (95, 0x24C6)),
    0x064D: ((10, 0x2A7F),),
    0x24D0: ((3, 0x251F), (8, 0x24CE)),
    0x24CE: ((38, 0x24C6),),
    0x24DE: ((2, 0x24C7), (10, 0x24C8)),
    0x24DF: ((1, 0x24E5), (12, 0x10F4)),
    0x24E0: ((1, 0x24E5), (14, 0x10F5)),
    0x24E1: ((17, 0x24E0), (39, 0x24CB)),
    0x24E5: ((6, 0x10AE),),
    0x10AE: ((1, 0x10AD),),
    0x10F4: ((1, 0x10CC),),
    0x10F5: ((1, 0x10CC),),
}


def roots(name):
    shift = [CLOCK, SPAN, WRAP]
    if name == "Days":
        return shift
    if name == "SameClock":
        return shift + [CLOCK, SPAN, (name, 0x24D0), (name, 0x24CD), (name, 0x24CD)]
    if name in ("Within", "Across", "Empty", "Shifted"):
        start = shift if name == "Shifted" else [("Point", 0x24C5)]
        return start + [(name, 0x24C5), (name, 0x24C5), (name, 0x24D6)]
    start = [CLOCK] if name.startswith("Last") else shift
    return start + [(name, PARTS[name.removeprefix("Last")])]


def frame_size(frame, core, token):
    require(frame.outcome == "return", "unexpected clock unwind")
    expected = CHILDREN.get(token, ())
    size = 1
    for child, (offset, rid) in zip(frame.children, expected, strict=True):
        entry, source, parent, il, via, target, method, name = child.row
        body = core.method(method)
        code, reference = core.site(parent, il, via)
        operand = "0A000158" if token == 0x064D else method
        require(source == target == CORE and parent == frame.row[6] and entry == frame.row[0] and
                il == f"IL_{offset:04X}" and via == operand and method == f"06{rid:06X}" and
                body.ordinary_il() and name == body.full_name and reference[0] == body.name and
                code[:2] == ("73" if body.name == ".ctor" else "28"), str(child.row))
        size += frame_size(child, core, rid)
    return size


def check(frames, raw, client, sha, core):
    remap = {}
    for i in range(1, client.counts[1] + 1):
        if client.string(client.row(1, i)[1]) in ("TimeOnly", "TimeSpan"):
            owner = type_ref(client, i)
            rid = next(j for j in range(1, core.counts[2] + 1) if core.type_name(j) == owner)
            require(i < 0x20 and 0x20 <= rid < 0x1000, "unexpected token width")
            remap[b"\x11" + (0x8000 | rid << 2).to_bytes(2, "big")] = bytes((0x11, i << 2 | 1))
    require(len(remap) == 2, "missing clock or duration reference")
    origin = ((name, owner, rid) for name in NAMES for _ in INPUTS for owner, rid in roots(name))
    counts, dispatch, entries = Counter(), [], 0
    for frame, (name, owner, rid) in zip(frames, origin, strict=True):
        entry, source, parent, il, operand, target, method, label = frame.row
        body = core.method(method)
        caller = client.method(parent).full_name
        require(entry == "Entry::" + name and caller == "Entry::" + owner and source == sha and
                target == CORE and method == f"06{rid:06X}" and label == body.full_name and body.ordinary_il(),
                str(frame.row))
        opcode = root_site(client, parent, il, operand, body, remap)
        dispatch.extend(([caller, il, opcode, operand, entry, parent], [label, il, "20000", method, entry, parent]))
        entries += frame_size(frame, core, rid)
        counts[rid] += 1
    require([row for row in raw if row[3].startswith("0A") or len(row[2]) == 5] == dispatch,
            "clock calls did not use their declared managed roots")
    events = Counter(event.event for frame in frames for event in frame.events())
    require(events == {"enter": entries, "return": entries}, "unexpected exception or service")
    require(counts == {0x24C5: 120, 0x251A: 45, 0x24D0: 5, 0x24D1: 40, 0x24CD: 10,
                       0x24D6: 20, 0x24DE: 10, 0x24DF: 10, 0x24E0: 10, 0x24E1: 15} and entries == 725,
            "wrong clock call counts")
    print("PASS 285 roots, 725 original calls including 45 Add, 20 IsBetween and 45 Deconstruct")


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

    def budget(rid):
        start = core.offset(core.method(f"06{rid:06X}").rva)
        require(data[start] & 3 == 3 and 0 < core.u16(start + 2) <= 8, "missing stack bound")
        return start + 2

    # The reference process never loads the private, modified test images.
    for label, name, status, at, replacement in (
        ("wrap-out", "Days", 5, direction(0x24D1, 2), "0000"),
        ("ticks-out", "Days", 5, direction(0x24CF, 2), "0100"),
        ("pair-out", "Pair", 5, direction(0x24DE, 1), "0100"),
        ("triple-out", "Triple", 5, direction(0x24DF, 3), "0000"),
        ("millis-out", "Millis", 5, direction(0x24E0, 4), "0000"),
        ("micros-out", "Micros", 5, direction(0x24E1, 5), "0100"),
        ("helper-out", "Triple", 5, direction(0x10F4, 1), "0100"),
        ("nested-out", "Micros", 5, direction(0x10F5, 4), "0000"),
        ("signed-bound", "Within", 5, local(0x24D6, "07030b0b0b") + 2, "0a"),
        ("signed-ticks", "Millis", 5, local(0x10F5, "07040b0b0b0b") + 5, "0a"),
        ("wrong-time", "Triple", 5, local(0x24DF, "070111845c") + 3, "8798"),
        ("wrong-clock", "Micros", 5, local(0x24E1, "070511879808080808") + 3, "845c"),
        ("unsigned-out", "Micros", 5, local(0x24E1, "070511879808080808") + 8, "09"),
        ("foreign-field", "Within", 5, il(0x24D6, "037bcf060004") + 2, "ec060004"),
        ("wrong-copy", "Micros", 5, il(0x24E1, "71e6010002") + 1, "17010002"),
        ("wrong-call", "Triple", 3, il(0x24DF, "28f4100006") + 1, "f5100006"),
        ("unassigned", "Pair", 3, il(0x24DE, "040228c824000654"), "03"),
        ("wrong-store", "Pair", 3, il(0x24DE, "040228c824000654") + 7, "55"),
        ("wrong-address", "Micros", 3, il(0x24E1, "1201120212031204") + 1, "00"),
        ("wrap-limit", "Days", 7, budget(0x24CF), "ffff"),
        ("range-limit", "Within", 7, budget(0x24D6), "ffff"),
        ("copy-limit", "Micros", 7, budget(0x24E1), "ffff"),
        ("helper-limit", "Millis", 7, budget(0x10F5), "ffff"),
    ):
        patch = bytes.fromhex(replacement)
        require(data[at:at + len(patch)] != patch, "empty variant")
        yield label, name, status, data[:at] + patch + data[at + len(patch):]


def caller_variants(client, caller):
    # Both IsBetween parameters are concrete TimeOnly values, even though
    # TimeSpan has the same machine width. Each output is signed and byref.
    data = caller.read_bytes()
    indices = {client.string(client.row(1, rid)[1]): rid for rid in range(1, client.counts[1] + 1)}

    def named(name):
        rid = indices[name]
        require(rid < 0x20 and type_ref(client, rid) == "System." + name, "unexpected type reference")
        return bytes((0x11, (rid << 2) | 1))

    def change(signature, tail):
        require(data.count(signature) == 1, "ambiguous reference")
        end = data.index(signature) + len(signature)
        return data[:end - len(tail)] + tail + data[end:]

    yield "foreign-bound", "Across", change(b"\x20\x02\x02" + named("TimeOnly") * 2, named("TimeSpan"))
    yield "unsigned-micros", "Micros", change(b"\x20\x05\x01" + b"\x10\x08" * 5, b"\x09")


def verify(hosts, runtime, out, source, baseline):
    out.mkdir(parents=True)
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "unknown framework")
    caller, oracle = reference(out, "ClockComponents", source.read_text(encoding="utf-8"), NAMES)
    caller_hash = digest(caller)
    print("ClockComponents.dll", caller_hash)
    require(list(oracle["Days"]) == [0, 1, -1, -10675199, 10675200] and oracle["Days"] == oracle["SameClock"],
            "missing tick extremes or wrap direction")
    require(list(oracle["Within"]) == [1, 0, 0, 1, 0] and list(oracle["Across"]) == [0, 1, 1, 0, 1] and
            not any(oracle["Empty"]) and list(oracle["Shifted"]) == [1, 1, 1, 0, 0], "unexpected half-open intervals")
    require(list(oracle["LastTriple"]) == [0, 23, 0, 12, 23] and oracle["LastTriple"] == oracle["LastMillis"] and
            list(oracle["LastMicros"]) == [0, 999, 123, 123, 543], "unexpected alias write order")
    with closing(Image(caller, caller_hash)) as client, closing(Image(fx[1], CORE)) as core:
        if baseline:
            prior, trace, frames = capture(baseline, fx, out, caller, "prior", NAMES, oracle)
            failed = {(name, x, status) for (name, x), (value, status) in prior.items()
                      if (value, status) != (oracle[name][INPUTS.index(x)], 0)}
            require(failed == {(n, x, 0) for n in ("LastTriple", "LastMillis") for x in (1, -2147483648, 2147483647)}
                    and sum(row[2] == "100D9" for row in trace) == 65
                    and Counter(f.row[6] for f in frames if f.row[7] == "System.TimeOnly::Add") ==
                    {"060024D1": 40, "060024D0": 5}, "unexpected pre-clock baseline")

        def positive(label, deps):
            values, trace, frames = capture(hosts, deps, out, caller, label, NAMES, oracle)
            require(all(values[name, x] == (v, 0) for name in NAMES for x, v in zip(INPUTS, oracle[name])),
                    "unexpected clock result")
            check(frames, trace, client, caller_hash, core)
            return trace, frames

        def reject(label, deps, name, status, image=caller):
            values, trace, frames = capture(hosts, deps, out, image, label, (name,), oracle)
            require(not trace and not frames and all(code == status for _, code in values.values()),
                    label + " should fail before dispatch")

        initial = positive("forward", fx)
        reject("missing", fx[:1], "Within", 5)
        reject("duplicate", [*fx, fx[1]], "Micros", 5)
        rejected = 2
        changed = out / "invalid-clock.dll"
        try:
            for label, entry, data in caller_variants(client, caller):
                changed.write_bytes(data)
                reject(label, fx, entry, 5, changed)
                rejected += 1
            for label, entry, status, data in mutations(core, fx[1]):
                changed.write_bytes(data)
                reject(label, [fx[0], changed], entry, status)
                rejected += 1
        finally:
            changed.unlink(missing_ok=True)
        require(digest(caller) == caller_hash and all(digest(p) == IMAGES[p.name] for p in fx),
                "original images changed")
        require(positive("reverse", fx[::-1]) == initial, "changed events after rejection or reverse loading")
        print(f"PASS {rejected * len(INPUTS)} rejected inputs and reverse-order recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("--hosts", "--runtime", "--out"):
        parser.add_argument(flag, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("ClockComponents.cs"))
    parser.add_argument("--baseline", type=Path)
    options = parser.parse_args()
    verify(options.hosts, options.runtime, options.out, options.source, options.baseline)
