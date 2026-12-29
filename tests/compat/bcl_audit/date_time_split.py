"""TASK-042. Check both System.DateTime.Deconstruct overloads on .NET 10.0.14.

Run with --hosts HOSTS --runtime FX --out NEW [--source DateTimeSplit.cs].
The optional --baseline HOSTS checks the NY15 legacy dispatch and aliased result.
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


AT, PAIR, PARTS, TICKS, KIND = 0x10AF, 0x1137, 0x1138, 0x1105, 0x10FD
ROOTS = {
    "Day": (AT, PAIR, 0x1069),
    "ClockLow": (AT, PAIR, 0x24CD),
    "ClockHigh": (AT, PAIR, 0x24CD),
    "RoundTrip": (AT, PAIR, KIND, 0x1075, TICKS, TICKS, KIND),
    "Overwrite": (PAIR, AT, PAIR, 0x1074, TICKS, TICKS, KIND),
    "Parts": (AT, PARTS),
    "Alias": (AT, PARTS),
    "Reconstruct": (AT, PARTS, 0x1061, PAIR, 0x1074, 0x1076, 0x1069),
    "DirectDay": (AT, 0x1076, 0x1069),
    "DirectClock": (AT, 0x24E3, 0x24CD),
    "DirectJoin": (0x1063, 0x24C5, 0x1074, TICKS),
    "DirectKind": (0x1075, KIND),
}
NAMES = tuple(ROOTS)

# Child calls by parent RID, IL offset and selected MethodDef in the pinned image.
CALLS = {
    (PAIR, 7, 0x1076): 35, (PAIR, 24, 0x24E3): 35,
    (PARTS, 4, 0x10F2): 15, (0x10F2, 9, 0x10F3): 15, (0x10F3, 35, 0x064C): 15,
    (0x064C, 10, 0x2A7F): 15, (0x10F3, 61, 0x063A): 15,
    (0x1076, 1, 0x105C): 45, (0x1076, 6, 0x105E): 45, (0x105C, 2, TICKS): 50,
    (0x24E3, 2, 0x1106): 40, (0x1106, 1, 0x10CC): 40, (0x1106, 16, 0x251A): 40,
    (0x24E3, 10, 0x251F): 40, (0x24E3, 15, 0x24C6): 40,
    (0x1074, 19, 0x24CD): 25, (0x1074, 25, 0x10AE): 25, (0x10AE, 1, 0x10AD): 25,
    (0x1075, 2, 0x1074): 10, (0x1075, 8, 0x10EF): 10, (0x10EF, 11, 0x10CC): 10,
    (0x10EF, 22, 0x10AD): 10, (0x1061, 4, 0x10B9): 5, (0x1061, 9, 0x105C): 5,
    (0x1063, 15, 0x105E): 5,
    (0x10B9, 4, 0x10DF): 5, (0x10DF, 31, 0x8133): 5, (0x10DF, 43, 0x110A): 5,
    (0x10DF, 57, 0x10A9): 3, (0x10DF, 50, 0x10A8): 2, (0x10DF, 67, 0x1CD9): 5,
    (0x10DF, 78, 0x1CD9): 5, (0x10DF, 93, 0x10E0): 5, (0x10DF, 103, 0x1CD9): 5,
}
SERVICES = {(0x1CD9, 22, 0x8364): 15, (0x10A9, 5, 0x812F): 3, (0x10A8, 5, 0x812F): 2}


def verify_frames(frames, trace, client, stamp, core):
    remap = {}
    for rid in range(1, client.counts[1] + 1):
        if client.string(client.row(1, rid)[1]) not in ("DateOnly", "TimeOnly", "DateTime", "DateTimeKind"):
            continue
        owner = type_ref(client, rid)
        local = next(i for i in range(1, core.counts[2] + 1) if core.type_name(i) == owner)
        require(0x20 <= local < 0x1000 and rid < 0x20, "unexpected TypeDefOrRef width")
        remap[b"\x11" + (0x8000 | local << 2).to_bytes(2, "big")] = bytes((0x11, (rid << 2) | 1))
    require(len(remap) == 4, "missing date TypeRef")
    generic = {"0A0000FA": "06002A7F", "0A0000FF": "06001CD9", "2B0000AF": "0600812F",
               "2B000265": "06008133", "2B0004B3": "06008364"}
    calls, services, outcomes = Counter(), Counter(), Counter()
    dispatch = []
    expected = ((name, rid) for name in NAMES for _ in INPUTS for rid in ROOTS[name])
    for frame, (name, rid) in zip(frames, expected, strict=True):
        entry, source, caller, site, operand, target, token, full = frame.row
        method = core.method(token)
        owner = client.method(caller).full_name
        require(entry == "Entry::" + name and owner == ("Entry::At" if rid == AT else entry) and
                source == stamp and target == CORE and token == f"06{rid:06X}" and
                frame.outcome == "return" and full == method.full_name and method.ordinary_il(), str(frame.row))
        opcode = root_site(client, caller, site, operand, method, remap)
        dispatch.extend(([owner, site, opcode, operand, entry, caller], [full, site, "20000", token, entry, caller]))
        for event in frame.events():
            outcomes[event.event] += 1
            if event.event not in ("enter", "service") or event.row == frame.row:
                continue
            start, src, parent, loc, via, dst, child, label = event.row
            code, reference = core.site(parent, loc, via)
            body = core.method(child)
            require(start == entry and src == dst == CORE and generic.get(via, via) == child and
                    body.ordinary_il() and label == body.full_name and code[:2] in ("28", "73") and
                    reference[0] == body.name, str(event))
            edges = calls if event.event == "enter" else services
            edges[int(parent[2:], 16), int(loc[3:], 16), int(child[2:], 16)] += 1
    require(calls == CALLS and services == SERVICES, "unexpected split or reconstruction edge")
    entries = len(frames) + sum(CALLS.values())
    require(outcomes == {"enter": entries, "return": entries, "service": sum(SERVICES.values())},
            "unexpected managed outcomes")
    sites = {(row[0], row[1]) for row in dispatch}
    require([r for r in trace if (r[0], r[1]) in sites or r[2] in ("20000", "20001")] == dispatch,
            "dispatch and frame evidence disagree")
    native = Counter((r[4], r[2], r[3]) for r in trace if 0x10000 <= int(r[2], 16) < 0x20000)
    require(native == {("Entry::RoundTrip", "10079", "00000000"): 5}, "expected GC.Collect only")
    print(f"PASS {len(frames)} roots, {entries} IL entries, {outcomes['service']} services")


def mutations(core, data):
    start = core.offset(core.method(f"06{PAIR:06X}").rva)
    start += 1 if data[start] & 3 == 2 else 4 * (core.u16(start) >> 12)

    def direction(rid, index):
        row = core.row(6, rid)[5] + index - 1
        require(core.row(8, row)[:2] == (2, index), "missing Out flag")
        at, stride, _ = core.tables[8]
        return at + (row - 1) * stride

    for label, name, at, before, after, status in (
        ("day-out", "Day", direction(PAIR, 1), "0200", "0000", 5),
        ("clock-out", "ClockLow", direction(PAIR, 2), "0200", "0100", 5),
        ("year-out", "Parts", direction(PARTS, 1), "0200", "0000", 5),
        ("wrong-source", "Day", start + 3, "17010002", "15010002", 5),
        ("wrong-store", "Day", start + 13, "15010002", "e6010002", 3),
        ("wrong-address", "Day", start + 17, "04", "03", 3),
    ):
        patch = bytes.fromhex(after)
        require(data[at:at + len(patch)].hex() == before, "wrong mutation location")
        yield label, name, data[:at] + patch + data[at + len(patch):], status


def verify(hosts, runtime, out, source, baseline):
    out.mkdir(parents=True)
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "unknown framework")
    caller, oracle = reference(out, "DateTimeSplit", source.read_text(encoding="utf-8"), NAMES)
    stamp = digest(caller)
    print("DateTimeSplit.dll", stamp)
    isolated = ("Day", "Parts", "DirectDay", "DirectClock", "DirectJoin", "DirectKind")
    with closing(Image(caller, stamp)) as client, closing(Image(fx[1], CORE)) as core:
        if baseline:
            prior, trace, _ = capture(baseline, fx, out, caller, "baseline", NAMES, oracle)
            legacy = dict(oracle, Alias=[29, 29, 28, 1, 31])
            require(all(prior[n, x] == (v, 0) for n in NAMES for x, v in zip(INPUTS, legacy[n])) and
                    sum(r[2:4] == ["100D9", "00000030"] for r in trace) == 50, "unexpected NY15 baseline")
            old, trace, frames = capture(baseline, [], out, caller, "baseline-empty", isolated, oracle)
            native = Counter(r[3] for r in trace if r[2] == "100D9")
            require(not frames and all(old[n, x] == (v, 0) for n in isolated for x, v in zip(INPUTS, oracle[n])) and
                    native["00000030"] == native["00000044"] == native["00000046"] == 10, "unexpected fallback")

        def positive(label, deps):
            values, trace, frames = capture(hosts, deps, out, caller, label, NAMES, oracle)
            require(all(values[n, x] == (v, 0) for n in NAMES for x, v in zip(INPUTS, oracle[n])),
                    "unexpected deconstruction result")
            verify_frames(frames, trace, client, stamp, core)
            return trace, frames

        def reject(label, deps, names, status, app=caller):
            selected = (names,) if isinstance(names, str) else names
            values, trace, frames = capture(hosts, deps, out, app, label, selected, oracle)
            require(not trace and not frames and all(code == status for _, code in values.values()),
                    label + " should fail before dispatch")

        initial = positive("forward", fx)
        reject("missing", fx[:1], isolated, 5)
        reject("no-facade", fx[1:], isolated, 5)
        reject("no-images", [], isolated, 5)
        reject("duplicate", [*fx, fx[1]], "Parts", 5)
        changed = out / "invalid-split.dll"
        try:
            for label, name, data, status in mutations(core, fx[1].read_bytes()):
                changed.write_bytes(data)
                reject(label, [fx[0], changed], name, status)
            # Change the caller's out TimeOnly to out DateOnly, retaining the
            # original System.Runtime scope and the same number of parameters.
            pair = next(f for f in initial[1] if f.row[6] == f"06{PAIR:06X}")
            reference_id = client.row(10, int(pair.row[4][2:], 16))[2]
            signature = client.blob(reference_id)
            require(len(signature) == 9 and signature[:5].hex() == "2002011011" and
                    signature[6:8].hex() == "1011" and signature[5] != signature[8], "unexpected pair signature")
            at = client.streams["#Blob"][0] + reference_id + len(signature)
            data = caller.read_bytes()
            require(data[at] == signature[-1], "unexpected TimeOnly token")
            changed.write_bytes(data[:at] + signature[5:6] + data[at + 1:])
            reject("wrong-overload", fx, "Day", 5, changed)
        finally:
            changed.unlink(missing_ok=True)
        require(digest(caller) == stamp and all(digest(p) == IMAGES[p.name] for p in fx), "original images changed")
        require(positive("reverse", fx[::-1]) == initial, "changed events after rejection or reverse loading")
        print("PASS 130 rejected inputs and reverse-order recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("--hosts", "--runtime", "--out"):
        parser.add_argument(flag, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("DateTimeSplit.cs"))
    parser.add_argument("--baseline", type=Path)
    options = parser.parse_args()
    verify(options.hosts, options.runtime, options.out, options.source, options.baseline)
