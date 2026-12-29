"""Check DateTime and TimeSpan value equality, box tests and hash IL on .NET 10.0.14 x64.

python -B tests/compat/bcl_audit/time_equality.py --hosts HOSTS --runtime FX --out NEW
Use --source PATH for an external TimeEquality.cs fixture and --baseline HOSTS
for a build predating the migration of these roots.
"""
import argparse
from contextlib import closing
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from list_add_linked import reference
from migration import require
from joint_pe import Image

# MethodDef RIDs in the hash-checked image only. Each tuple is a root and the
# actual call chain that should run under that root for each individual input.
CTOR = (0x251A,)
DATE_CTOR = (0x10AF,)
DATE, OTHER = "Date", "OtherDate"
DATE_HASH = (0x10FA, 0x1105)
SPAN_HASH = (0x2537, 0x16EF)
DATE_BOX = (0x10E6, 0x1131)
SPAN_BOX = (0x2534, 0x2535, 0x2536, 0x2576)
DATE_MISS = (0x10E6,)
SPAN_MISS = (0x2534,)
ROOTS = {
    "DateEqual": (DATE, OTHER, (0x1131,)),
    "DateDifferent": (DATE, OTHER, (0x1132, 0x1131)),
    "DateStatic": (DATE, OTHER, (0x10E8, 0x1131)),
    "DateTyped": (DATE, OTHER, (0x10E7, 0x1131)),
    "SpanStatic": (CTOR, CTOR, (0x2536, 0x2576)),
    "SpanTyped": (CTOR, CTOR, (0x2535, 0x2536, 0x2576)),
    "DateHash": (DATE, DATE_HASH),
    "SpanHash": (CTOR, SPAN_HASH),
    "DateBox": (DATE, OTHER, DATE_BOX),
    "SpanBox": (CTOR, CTOR, SPAN_BOX),
    "DateForeign": (DATE, CTOR, DATE_MISS),
    "SpanForeign": (CTOR, DATE, SPAN_MISS),
    "DateNull": (DATE, DATE_MISS),
    "SpanNull": (CTOR, SPAN_MISS),
    "BothHash": (DATE, DATE_HASH, CTOR, SPAN_HASH),
    "BothBox": (DATE, DATE, DATE_BOX, CTOR, SPAN_MISS),
    "DateLiteral": (DATE, DATE_MISS),
    "SpanInteger": (CTOR, SPAN_MISS),
    "SpanReadOnly": (SPAN_HASH, SPAN_HASH),
    "DateReadOnly": (DATE_HASH, DATE_HASH),
    "Retained": (OTHER, CTOR, DATE, DATE_BOX, CTOR, SPAN_BOX),
}
NAMES = tuple(ROOTS)


def type_ref(client, rid):
    scope, name, namespace = client.row(1, rid)
    require(scope & 3 == 2 and client.string(client.row(35, scope >> 2)[6]) == "System.Runtime" and
            client.string(namespace) == "System", "wrong time type identity")
    return "System." + client.string(name)


def member(client, token, offset, operand, target):
    code = bytes.fromhex(client.site(token, offset, operand)[0])
    require(operand.startswith("0A"), "missing original MemberRef")
    parent, name, signature = client.row(10, int(operand[2:], 16))
    rid = parent >> 3
    require(parent & 7 == 1 and 0 < rid < 32, "expected small fixture TypeRef")
    owner = type_ref(client, rid)
    raw_il = offset
    if code.startswith(b"\xfe\x16"):
        constraint = int.from_bytes(code[2:6], "little")
        require(constraint >> 24 == 1 and type_ref(client, constraint & 0xffffff) == target.owner and
                owner == "System.Object" and target.name in ("Equals", "GetHashCode") and code[6] == 0x6f,
                "wrong constraint or declaration")
        raw_il = f"IL_{int(offset[3:], 16) + 6:04X}"
    else:
        require(owner == target.owner and code[0] == (0x73 if target.name == ".ctor" else 0x28),
                "wrong call target or form")
    local_type = bytes((0x11, (rid << 2) | 1))
    inline_type = bytes.fromhex("11845c" if target.owner == "System.DateTime" else "1187a4")
    actual = client.blob(signature)
    mapped = target.signature.replace(inline_type, local_type)
    if target.full_name == "System.DateTime::.ctor":
        require(actual and actual[-1] & 3 == 1 and type_ref(client, actual[-1] >> 2) == "System.DateTimeKind",
                "wrong date kind reference")
        mapped = mapped.replace(bytes.fromhex("118464"), bytes((0x11, actual[-1])))
    require(client.string(name) == target.name and actual == mapped, "wrong overload")
    return raw_il, f"{code[-5]:02X}"


def verify_frames(frames, traces, client, caller_hash, core):
    # Both setup constructors must enter CoreLib through their actual call sites.
    expected = ((name, item) for name in NAMES for _ in INPUTS for item in ROOTS[name])
    require(not any(row[2] in ("100CA", "100D9") for row in traces), "native time fallback")
    dispatch = []
    calls_seen = 0
    for frame, (name, item) in zip(frames, expected, strict=True):
        chain = DATE_CTOR if isinstance(item, str) else item
        caller_name = item if isinstance(item, str) else "Span" if chain == CTOR else name
        calls_seen += len(chain)
        entry, source, token, offset, operand, destination, method, label = frame.row
        site = client.method(token).full_name
        target = core.method(method)
        require(entry == "Entry::" + name and site == "Entry::" + caller_name and
                source == caller_hash and destination == CORE and method == f"06{chain[0]:06X}" and
                label == target.full_name and target.ordinary_il() and frame.outcome == "return", str(frame.row))
        raw_il, opcode = member(client, token, offset, operand, target)
        dispatch.extend(([site, raw_il, opcode, operand, entry, token],
                         [label, offset, "20000", method, entry, token]))
        calls = []
        for event in frame.events():
            require(event.event in ("enter", "return"), "unexpected service or exception")
            if event.event != "enter" or event.row == frame.row:
                continue
            root, image, caller, il, argument, library, child, full_name = event.row
            body = core.method(child)
            require(root == entry and image == library == CORE and caller == method and argument == child and
                    body.ordinary_il() and body.full_name == full_name and
                    core.site(caller, il, argument)[0].startswith("28"), str(event))
            calls.append(int(child[2:], 16))
            method = child
        require(tuple(calls) == chain[1:], "wrong nested calls in " + name)
    sites = {(row[0], row[1]) for row in dispatch}
    require([row for row in traces if tuple(row[:2]) in sites or row[2] == "20000"] == dispatch,
            "missing or extra dispatch")
    print(f"PASS {len(frames)} time roots, {calls_seen} IL calls")


def reject_invalid(hosts, fx, out, caller, oracle, client, core):
    # Only NovaCLR receives these private variants. Keep the reference runtime
    # and the original caller intact, including the expected outputs.
    image = fx[1].read_bytes()

    def il(rid, offset, operand):
        code = core.method(f"06{rid:06X}").code
        require(image.count(code) == 1 and code[offset:offset + 4] == bytes.fromhex(operand),
                "unexpected IL at mutation site")
        return image.index(code) + offset

    table, stride, _ = core.tables[6]
    flags = table + (0x2537 - 1) * stride + 6
    require(image[flags:flags + 2] == b"\xc6\x00", "expected a reuse-slot override")
    variants = (
        ("wrong-isinst", "DateBox", il(0x10E6, 2, "17010002"), "e9010002", 5),
        ("wrong-unbox", "SpanBox", il(0x2534, 10, "e9010002"), "17010002", 5),
        ("wrong-load", "DateTyped", il(0x10E7, 2, "17010002"), "e9010002", 5),
        ("wrong-field", "SpanHash", il(0x2537, 2, "ec060004"), "ed060004", 5),
        ("new-slot", "SpanHash", flags, "c601", 5),
    )
    clone = out / "invalid-time.dll"
    try:
        for label, name, pos, replacement, expected in variants:
            data = bytes.fromhex(replacement)
            clone.write_bytes(image[:pos] + data + image[pos + len(data):])
            values, traces, frames = capture(hosts, [fx[0], clone], out, caller, label, (name,), oracle)
            require(not frames and not traces and all(status == expected for _, status in values.values()),
                    label + " must be rejected before execution")
        # Keep the declaration and byref unchanged. Substituting DateTime for
        # TimeSpan in constrained. must fail verification even for identical
        # Object.GetHashCode signatures.
        types = {type_ref(client, i): i for i in range(1, client.counts[1] + 1)
                 if client.string(client.row(1, i)[1]) in ("DateTime", "TimeSpan")}
        span = next(m for i in range(1, client.counts[6] + 1)
                    if (m := client.method(f"06{i:06X}")).full_name == "Entry::SpanHash")
        source = caller.read_bytes()
        prefix = b"\xfe\x16" + (0x01000000 | types["System.TimeSpan"]).to_bytes(4, "little")
        require(source.count(span.code) == 1 and span.code.count(prefix) == 1, "missing hash prefix")
        pos = source.index(span.code) + span.code.index(prefix) + 2
        data = (0x01000000 | types["System.DateTime"]).to_bytes(4, "little")
        clone.write_bytes(source[:pos] + data + source[pos + 4:])
        values, traces, frames = capture(hosts, fx, out, clone, "wrong-constraint", ("SpanHash",), oracle)
        require(not frames and not traces and all(status == 3 for _, status in values.values()),
                "mismatched constrained receiver")
    finally:
        clone.unlink(missing_ok=True)


def verify(hosts, runtime, out, source, baseline):
    out.mkdir(parents=True)
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "unexpected framework")
    caller, oracle = reference(out, "TimeEquality", source.read_text(encoding="utf-8"), NAMES)
    caller_hash = digest(caller)
    with closing(Image(caller, caller_hash)) as client, closing(Image(fx[1], CORE)) as core:
        if baseline:
            values, traces, frames = capture(baseline, fx, out, caller, "before", NAMES, oracle)
            require(not frames and all(values[name, x] == (v, 0) for name in NAMES
                                       for x, v in zip(INPUTS, oracle[name])) and
                    {"100CA", "100D9"} <= {row[2] for row in traces}, "unexpected pre-migration path")
        for order, libraries in (("forward", fx), ("reverse", fx[::-1])):
            values, traces, frames = capture(hosts, libraries, out, caller, order, NAMES, oracle)
            require(all(values[name, x] == (v, 0) for name in NAMES for x, v in zip(INPUTS, oracle[name])),
                    order + " produced wrong values")
            verify_frames(frames, traces, client, caller_hash, core)
        values, traces, frames = capture(hosts, fx[:1], out, caller, "missing", NAMES, oracle)
        require(not frames and not traces and all(status == 5 for _, status in values.values()),
                "missing CoreLib must reject before execution")
        reject_invalid(hosts, fx, out, caller, oracle, client, core)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("--hosts", "--runtime", "--out"):
        parser.add_argument(flag, required=True, type=Path)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("TimeEquality.cs.in"))
    parser.add_argument("--baseline", type=Path)
    options = parser.parse_args()
    verify(options.hosts, options.runtime, options.out, options.source, options.baseline)
