"""Check TimeSpan and DateTime CompareTo(Object) with .NET 10.0.14 x64.

python -B tests/compat/bcl_audit/time_object_order.py --hosts HOSTS --runtime FX --out NEW
Requires Python 3.11+, SDK 10.0.403 and matched plain/audit hosts. Pass --baseline
OLD for the NY14 dispatch comparison or --source CS for an external fixture.
Nonzero exit means a build, oracle, dispatch, event or rejection mismatch.
"""
import argparse
from contextlib import closing
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from list_add_linked import reference
from migration import require
from only_kind import root_site, type_ref
from joint_pe import Image


# RIDs and offsets below apply to the verified CoreLib only. Each constructor
# is called from a local helper. CompareTo is called directly on its result.
SPAN, DATE, LOCAL = "Span", "Date", "Local"
S, D, LENGTH = 0x2530, 0x10DD, 0x09E2
CTOR = {SPAN: 0x251A, DATE: 0x10AF, LOCAL: 0x10AF}
CASES = {
    "SpanBox": (SPAN, SPAN, S),
    "SpanNull": (SPAN, S),
    "DateBox": (DATE, LOCAL, D),
    "DateNull": (DATE, D),
    "EqualTicks": (LOCAL, DATE, D),
    "Retained": (SPAN, SPAN, S),
    "SpanForeign": (SPAN, DATE, -S, SPAN, S),
    "DateForeign": (DATE, SPAN, -D, LOCAL, D),
    "SpanInteger": (SPAN, -S, LENGTH),
    "DateText": (DATE, -D, LENGTH),
}
NAMES = tuple(CASES)


def token(rid):
    return f"06{rid:06X}"


def expected():
    for name, sequence in CASES.items():
        for _ in INPUTS:
            for step in sequence:
                if step in CTOR:
                    yield name, step, CTOR[step], False
                else:
                    yield name, name, abs(step), step < 0


def children(rid, failed, null):
    """Model the actual nesting, including the typed and static overloads."""
    def call(parent, offset, child, body=()):
        row = (parent, offset, child)
        if body is None:
            return [(*row, "service")]
        return [(*row, "enter"), *body, (*row, "return")]

    if rid not in (S, D) or null:
        return []
    if failed:
        offset, resource = (0x1C, 0x1FF1) if rid == S else (0x0D, 0x1FDC)
        return [*call(rid, offset, resource, call(resource, 5, 0x1F56, None)),
                *call(rid, offset + 5, 0x0C87, None), (rid, offset + 10, rid, "throw")]
    if rid == S:
        compare = call(0x2531, 7, 0x252F, call(0x252F, 13, 0x16EC))
        return call(S, 0x16, 0x2531, compare)
    ticks = call(0x10DC, 2, 0x1105) + call(0x10DC, 10, 0x1105)
    return call(D, 0x24, 0x10DC, ticks)


def check(frames, trace, client, core):
    kind, = [i for i in range(1, client.counts[1] + 1)
             if client.string(client.row(1, i)[1]) == "DateTimeKind"]
    require(kind < 32 and type_ref(client, kind) == core.type_name(0x119) == "System.DateTimeKind",
            "wrong DateTimeKind")
    remap = {bytes.fromhex("118464"): bytes((0x11, (kind << 2) | 1))}
    roots = []
    throws = comparisons = 0
    for frame, (name, owner, rid, failed) in zip(frames, expected(), strict=True):
        entry, source, caller, site, operand, image, target, label = frame.row
        method = core.method(target)
        caller_name = client.method(caller).full_name
        require(entry == "Entry::" + name and caller_name == "Entry::" + owner and
                source == client.sha and image == CORE and target == token(rid) and method.ordinary_il() and
                label == method.full_name and frame.outcome == ("unwind" if failed else "return"), str(frame.row))
        raw, opcode = root_site(client, caller, site, operand, method, remap)
        roots.extend(([caller_name, raw, opcode, operand, entry, caller],
                      [label, site, "20001" if failed else "20000", target, entry, caller]))
        if rid in (S, D):
            require(method.name == "CompareTo" and method.signature == bytes.fromhex("2001081c") and
                    method.flags == 0x1E6 and not method.impl, "wrong CompareTo overload")
            comparisons += 1
        throws += failed
        graph = children(rid, failed, name in ("SpanNull", "DateNull"))
        for event, (parent, offset, child, action) in zip(list(frame.events())[1:-1], graph, strict=True):
            root, src, outer, il, via, destination, inner, full = event.row
            body = core.method(inner)
            require(root == entry and src == destination == CORE and outer == token(parent) and
                    il == f"IL_{offset:04X}" and inner == token(child) and full == body.full_name and
                    event.event == action, str(event))
            if action == "throw":
                require(via == "00000000" and body.code[offset] == 0x7A, "wrong throw origin")
            else:
                require(via == inner and (action == "service" or body.ordinary_il()), "wrong IL child")
                core.site(outer, il, via)
    sites = {(r[4], r[5], r[1]) for r in roots}
    require([r for r in trace if (r[4], r[5], r[1]) in sites] == roots, "missing or duplicated dispatch")
    require(not any(r[2] in ("100CA", "100D9") for r in trace), "legacy comparison")
    collects = 0
    for name, site, op, ref, entry, method in trace:
        if name != "Entry::Retained" or op != "28" or not ref.startswith("0A"):
            continue
        if client.reference(ref) == ("Collect", "000001", ""):
            parent = client.row(10, int(ref[2:], 16))[0]
            require(name == entry and parent & 7 == 1 and type_ref(client, parent >> 3) == "System.GC" and
                    client.site(method, site, ref)[0].startswith("28"), "wrong GC call")
            collects += 1
    require(collects == len(INPUTS), "expected GC.Collect between boxing and comparison")
    print(f"PASS {comparisons} CompareTo(Object) roots, {throws} throws, {len(frames)} total roots")


def baseline_check(hosts, fx, out, caller, oracle):
    values, trace, frames = capture(hosts, fx, out, caller, "before", NAMES, oracle)
    # The old handlers generate the generic ArgumentException message (46
    # characters). Its HResult is the same as the correct, typed exception.
    for name in NAMES:
        for x, result in zip(INPUTS, oracle[name], strict=True):
            if name in ("SpanInteger", "DateText"):
                require(result == (-2147024809 ^ 32), "unexpected reference message")
                result = -2147024809 ^ 46
            require(values[name, x] == (result, 0), f"unexpected old result {name} {x}")
    native = {S: ("100CA", "00000099"), D: ("100D9", "0000002E")}
    require([(row[0], *row[2:4]) for row in trace if row[2] in ("100CA", "100D9")] ==
            [("Entry::" + name, *native[rid]) for name, _, rid, _ in expected() if rid in native] and
            not any(f.row[6] in (token(S), token(D)) for f in frames), "unexpected old comparison dispatch")
    print("PASS reproduced 60 old native comparisons and 10 message mismatches")


def reject_invalid(hosts, fx, out, caller, oracle, core, client):
    def reject(group, images, app, names, status, diagnostic):
        values, trace, frames = capture(hosts, images, out, app, group, names, oracle)
        log = (out / (group + ".priority_plain.log")).read_text(encoding="utf-8")
        require(not trace and not frames and all(code == status for _, code in values.values()) and
                log.count(diagnostic) == len(values), f"{group} must be rejected before dispatch")
        print(f"PASS {group} rejected {len(values)} rows, status={status}")

    reject("without-core", fx[:1], caller, NAMES, 5, "assembly: missing identity")
    original = fx[1].read_bytes()
    clone = out / "invalid-order.dll"
    # Keep opcode and width but substitute the other real owner in only one
    # of isinst and unbox.any. Even the null branch must reject during linking.
    tests = (
        ("wrong-isinst", S, 6, 0x75, 0x020001E9, 0x02000117, ("SpanBox", "SpanNull", "SpanForeign")),
        ("wrong-unbox", D, 31, 0xA5, 0x02000117, 0x020001E9, ("DateBox", "DateNull", "DateForeign")),
    )
    try:
        for group, rid, offset, opcode, owner, other, names in tests:
            code = core.method(token(rid)).code
            require(original.count(code) == 1 and code[offset] == opcode and
                    code[offset + 1:offset + 5] == owner.to_bytes(4, "little"), "unexpected comparison IL")
            pos = original.index(code) + offset + 1
            clone.write_bytes(original[:pos] + other.to_bytes(4, "little") + original[pos + 4:])
            reject(group, [fx[0], clone], caller, names, 5, "invalid linked time type test")

        # Even a string or null argument cannot bind a non-existent
        # CompareTo(String) overload in place of CompareTo(Object).
        refs = [client.row(10, i)[2] for i in range(1, client.counts[10] + 1)
                if client.reference(f"0A{i:06X}") == ("CompareTo", "2001081c", "")]
        require(len(refs) == 2, "expected two Object comparisons")
        bad = bytearray(caller.read_bytes())
        for index in set(refs):
            pos = client.streams["#Blob"][0] + index
            require(bad[pos:pos + 5] == bytes.fromhex("042001081c"), "unexpected comparison blob")
            bad[pos + 4] = 0x0E
        clone.write_bytes(bad)
        reject("wrong-ref", fx, clone, ("SpanNull", "DateNull", "DateText"), 5, "unbound external method")
    finally:
        clone.unlink(missing_ok=True)


def verify(hosts, runtime, out, source, baseline):
    out.mkdir(parents=True)
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "unexpected framework")
    caller, oracle = reference(out, "TimeObjectOrder", source.read_text(encoding="utf-8"), NAMES)
    with closing(Image(caller, digest(caller))) as client, closing(Image(fx[1], CORE)) as core:
        if baseline:
            baseline_check(baseline, fx, out, caller, oracle)
        for group, images in (("forward", fx), ("reverse", fx[::-1])):
            values, trace, frames = capture(hosts, images, out, caller, group, NAMES, oracle)
            for name in NAMES:
                for x, result in zip(INPUTS, oracle[name], strict=True):
                    require(values[name, x] == (result, 0), f"{name} {x} got {values[name, x]}")
            check(frames, trace, client, core)
        reject_invalid(hosts, fx, out, caller, oracle, core, client)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out", "baseline"):
        parser.add_argument("--" + option, type=Path, required=option != "baseline")
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("TimeObjectOrder.cs"))
    verify(**vars(parser.parse_args()))
