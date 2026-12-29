"""Check TimeSpan IL roots, nested calls and overflow unwinding on .NET 10.0.14 x64.

python -B tests/compat/bcl_audit/time_span_operators.py --hosts HOSTS --runtime FX --out NEW
Use --baseline OLD_HOSTS to demonstrate the pre-migration route on the same caller.
"""
import argparse
from contextlib import closing
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from list_add_linked import reference
from migration import require
from joint_pe import Image

# MethodDef RIDs are meaningful only in the hash-checked image below.
PROPERTIES = {
    "Components": (0x2520, 0x2521, 0x2525, 0x2526, 0x2522, 0x2523, 0x2524),
    "Totals": (0x2527, 0x2528, 0x252C, 0x252D, 0x2529, 0x252A, 0x252B),
}
RELATIONS = {
    "Equal": 0x2576, "Other": 0x2577, "Less": 0x2578, "AtMost": 0x2579,
    "Greater": 0x257A, "AtLeast": 0x257B,
}
OPS = {
    **RELATIONS, "Compare": 0x252F, "CompareTo": 0x2531,
    "Same": 0x2536, "InstanceSame": 0x2535, "Plus": 0x2570, "From": 0x2551,
    "Add": 0x2571, "Subtract": 0x256F, "Negate": 0x256E, "Duration": 0x2533,
    "Ratio": 0x2575, "InstanceAdd": 0x252E, "InstanceSubtract": 0x254D, "InstanceNegate": 0x254B,
}
# The fixture constructs the two operands directly. A unary method constructs
# one value, except From, which calls the public FromTicks factory instead.
UNARY = {*PROPERTIES, "Plus", "Negate", "Duration", "InstanceNegate", "NegateLimit", "DurationLimit"}
TICKS_CTOR = 0x251A
LIMITS = {
    "AddLimit": (0x2571, 0x2466, 0x22EE), "SubtractLimit": (0x256F, 0x2466, 0x22EE),
    "NegateLimit": (0x256E, 0x2465, 0x22EA), "DurationLimit": (0x2533, 0x2467, 0x22E5),
}
NAMES = (*PROPERTIES, *OPS, *LIMITS)
NESTED = {
    0x252F: (0x16EC,), 0x2531: (0x252F, 0x16EC),
    0x2536: (0x2576,), 0x2535: (0x2536, 0x2576), 0x2575: (0x251F, 0x251F),
    0x252E: (0x2571, 0x251A), 0x254D: (0x256F, 0x251A), 0x254B: (0x256E, 0x251A),
    0x2551: (0x251A,), 0x2571: (0x251A,), 0x256F: (0x251A,),
    0x256E: (0x251A,), 0x2533: (0x251A,),
}


def expected():
    for name in NAMES:
        for x in INPUTS:
            if name != "From":
                for _ in range(1 if name in UNARY else 2):
                    yield name, TICKS_CTOR, "return", ()
            if name in PROPERTIES:
                for rid in PROPERTIES[name]:
                    yield name, rid, "return", ()
            else:
                if name in LIMITS:
                    rid, helper, resource = LIMITS[name]
                    overflow = x > 0 if helper == 0x2466 else x < 0
                    if overflow:
                        yield name, rid, "unwind", (helper, resource)
                        continue
                else:
                    rid = OPS[name]
                yield name, rid, "return", NESTED.get(rid, ())
                if rid in (0x2570, 0x2551, 0x2571, 0x256F, 0x256E, 0x2533, 0x252E, 0x254D, 0x254B):
                    yield name, 0x251F, "return", ()


def member(client, operand, target):
    require(operand.startswith("0A"), "expected MemberRef")
    parent, member_name, signature = client.row(10, int(operand[2:], 16))
    rid = parent >> 3
    require(parent & 7 == 1 and 0 < rid < 32, "expected small TypeRef in fixture")
    scope, name, namespace = client.row(1, rid)
    require((client.string(namespace), client.string(name)) == ("System", "TimeSpan") and
            scope & 3 == 2 and client.string(client.row(35, scope >> 2)[6]) == "System.Runtime",
            "foreign TimeSpan reference")
    # Translate the pinned TimeSpan TypeDef to the fixture's TypeRef in all value slots.
    mapped = target.signature.replace(bytes.fromhex("1187a4"), bytes((0x11, (rid << 2) | 1)))
    require(client.string(member_name) == target.name and client.blob(signature) == mapped, "wrong overload")


def verify_frames(frames, traces, client, caller_hash, core):
    entries, constructor_ops = [], set()
    for frame, (name, rid, outcome, nested) in zip(frames, expected(), strict=True):
        entry, sha, token, offset, operand, image, callee, label = frame.row
        target = core.method(callee)
        require(entry == "Entry::" + name == client.method(token).full_name and sha == caller_hash and
                image == CORE and callee == f"06{rid:06X}" and target.owner == "System.TimeSpan" and
                label == target.full_name and target.ordinary_il() and frame.outcome == outcome, str(frame.row))
        opcode = client.site(token, offset, operand)[0][:2]
        if rid == TICKS_CTOR:
            constructor_ops.add(opcode)
        else:
            require(opcode == "28", "wrong call opcode")
        member(client, operand, target)
        entries.append([entry, offset, opcode, operand, entry, token])
        children, services, thrown = [], [], []
        for event in frame.events():
            if event.event not in ("enter", "service", "throw") or event.row == frame.row:
                continue
            root, source, caller, il, arg, destination, method, full_name = event.row
            body = core.method(method)
            require(root == entry and source == destination == CORE and body.full_name == full_name, str(event))
            if event.event == "throw":
                require(caller == method and body.code[int(il[3:], 16)] == 0x7A, "unexpected throw site")
                thrown.append(int(method[2:], 16))
                continue
            core.site(caller, il, arg)
            require(arg == method, "unexpected indirect call")
            if event.event == "service":
                services.append(int(method[2:], 16))
            else:
                require(body.ordinary_il(), "missing nested IL")
                children.append(int(method[2:], 16))
        failure = outcome == "unwind"
        require(tuple(children) == nested and thrown == ([nested[0]] if failure else []) and
                services == ([0x1F56, 0x1C30] if failure else []), "wrong nested calls " + entry)
    require(constructor_ops == {"28", "73"}, "need call and newobj constructors")
    sites = {(row[0], row[1]) for row in entries}
    require([row for row in traces if tuple(row[:2]) in sites] == entries, "missing call or native fallback")
    print(f"PASS {len(entries)} roots including {sum(f.row[7].endswith('::.ctor') for f in frames)} constructors, "
          f"{len(set(OPS.values()))} operators/methods, {sum(f.outcome == 'unwind' for f in frames)} overflow paths")


def reject_invalid_borrows(hosts, fx, out, caller, oracle, core):
    # Only the NovaCLR hosts see these isolated variants. Keep the CLR
    # reference, caller and expected results identical to the ordinary run.
    original = fx[1].read_bytes()
    compare = core.method("0600252F").code
    require(original.count(compare) == 1 and compare[:3] == bytes.fromhex("0f007c") and
            compare[13:] == bytes.fromhex("28ec1600062a"), "unexpected comparison body")
    start = original.index(compare)
    field = int.from_bytes(compare[3:7], "little")
    rid = field & 0xffffff
    flags, name, signature = core.row(4, rid)
    require(field >> 24 == 4 and flags == 0x23 and core.string(name) == "_ticks" and
            core.blob(signature) == bytes.fromhex("060a"), "unexpected ticks layout")
    table, stride, _ = core.tables[4]
    access = table + (rid - 1) * stride
    method = core.method("060016EB")
    require(method.full_name == "System.Int64::CompareTo" and method.signature == bytes.fromhex("2001081c"),
            "unexpected object overload")
    tests = (
        ("wrong-field", start + 3, (field + 1).to_bytes(4, "little"), 5),
        ("by-value", start + 2, bytes((0x7b,)), 3),
        ("mutable", access, (flags & ~0x20).to_bytes(2, "little"), 5),
        ("object-overload", start + 14, bytes.fromhex("eb160006"), 5),
    )
    clone = out / "invalid-time.dll"
    try:
        for group, pos, data, status in tests:
            clone.write_bytes(original[:pos] + data + original[pos + len(data):])
            values, traces, frames = capture(hosts, [fx[0], clone], out, caller, group,
                                             ("Compare", "CompareTo"), oracle)
            require(not traces and not frames and all(code == status for _, code in values.values()),
                    group + " must be rejected before execution")
    finally:
        clone.unlink(missing_ok=True)


def verify(hosts, runtime, out, baseline):
    out.mkdir(parents=True)
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "unexpected framework")
    source = Path(__file__).with_name("TimeSpanOperators.cs").read_text(encoding="utf-8")
    caller, oracle = reference(out, "TimeSpanOperators", source, NAMES)
    caller_hash = digest(caller)
    with closing(Image(caller, caller_hash)) as client, closing(Image(fx[1], CORE)) as core:
        if baseline:
            values, traces, frames = capture(baseline, fx, out, caller, "before", NAMES, oracle)
            require(all(values[n, x] == (v, 0) for n in NAMES for x, v in zip(INPUTS, oracle[n])),
                    "unexpected baseline result")
            require(not any(int(f.row[6][2:], 16) in {*OPS.values(), TICKS_CTOR} for f in frames if f.row[5] == CORE),
                    "baseline already uses operator or constructor IL")
            require(sum(row[2:4] == ["100CA", "00000080"] for row in traces) ==
                    sum(rid == TICKS_CTOR for _, rid, _, _ in expected()), "missing native constructors")
            require(all(any(t[0] == "Entry::" + n and t[2] == "100CA" and t[3] != "00000080"
                            for t in traces) for n in OPS), "missing native baseline")
        missing, _, frames = capture(hosts, fx[:1], out, caller, "without-core", NAMES, oracle)
        require(not frames and all(missing[n, x][1] == 5 for n in NAMES for x in INPUTS),
                "missing implementation did not fail closed")
        log = (out / "without-core.priority_plain.log").read_text(encoding="utf-8")
        require(log.count("assembly: missing identity") >= len(NAMES) * len(INPUTS),
                "unexpected missing implementation diagnostic")
        reject_invalid_borrows(hosts, fx, out, caller, oracle, core)
        for group, order in (("forward", fx), ("reverse", fx[::-1])):
            values, traces, frames = capture(hosts, order, out, caller, group, NAMES, oracle)
            require(all(values[n, x] == (result, 0) for n in NAMES for x, result in zip(INPUTS, oracle[n])),
                    "TimeSpan output mismatch")
            verify_frames(frames, traces, client, caller_hash, core)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out", "baseline"):
        parser.add_argument("--" + option, type=Path, required=option != "baseline")
    verify(**vars(parser.parse_args()))
