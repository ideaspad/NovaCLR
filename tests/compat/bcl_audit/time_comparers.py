"""Execute the closed DateTime and TimeSpan comparer paths on .NET 10.0.14 x64.

python -B tests/compat/bcl_audit/time_comparers.py --hosts HOSTS --runtime FX --out NEW
Pass --source PATH for an external TimeComparers.cs fixture. An optional
--baseline HOSTS should have the legacy DateTime.Compare route and no typed
generic comparer support for these types.
"""
import argparse
from collections import Counter
from contextlib import closing
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from list_add import COLLECTIONS
from list_add_linked import reference
from migration import require
from joint_pe import Image


# The numeric tokens below apply only to the hash-checked framework.
DATE, SPAN = "DateTime", "TimeSpan"
FIRST, OTHER, SPAN_CTOR = "Date", "DateOther", "Span"
SETUP = {FIRST: (DATE, 0x10AF), OTHER: (DATE, 0x10AF), SPAN_CTOR: (SPAN, 0x251A)}
DE, SE, DC, SC = (DATE, 0xA2BE), (SPAN, 0xA2BE), (DATE, 0xA2B0), (SPAN, 0xA2B0)
DATE_EQ = (DATE, 0xA2CD, 0x10E7, 0x1131)
SPAN_EQ = (SPAN, 0xA2CD, 0x2535, 0x2536, 0x2576)
DATE_HASH = (DATE, 0xA2CE, 0x10FA, 0x1105)
SPAN_HASH = (SPAN, 0xA2CE, 0x2537, 0x16EF)
DATE_CMP = (DATE, 0xA303, 0x10DE, 0x10DC, 0x1105, 0x1105)
SPAN_CMP = (SPAN, 0xA303, 0x2531, 0x252F, 0x16EC)
ROOTS = {
    "DateCompare": (FIRST, OTHER, (DATE, 0x10DC, 0x1105, 0x1105)),
    "DateCompareTo": (FIRST, OTHER, (DATE, 0x10DE, 0x10DC, 0x1105, 0x1105)),
    "DateEquals": (DE, FIRST, OTHER, DATE_EQ),
    "SpanEquals": (SE, SPAN_CTOR, SPAN_CTOR, SPAN_EQ),
    "DateHash": (DE, FIRST, DATE_HASH),
    "SpanHash": (SE, SPAN_CTOR, SPAN_HASH),
    "DateOrder": (DC, FIRST, OTHER, DATE_CMP),
    "SpanOrder": (SC, SPAN_CTOR, SPAN_CTOR, SPAN_CMP),
    "Repeated": (SC, SC, DE, DE),
    "Distinct": (DC, DC, SC, DE, SE, DC, DE),
    "Both": (DC, FIRST, OTHER, DATE_CMP, SC, SPAN_CTOR, SPAN_CTOR, SPAN_CMP,
             SE, SPAN_CTOR, SPAN_CTOR, SPAN_EQ, DE, FIRST, OTHER, DATE_EQ),
    "Retained": (SE, DC, SPAN_CTOR, SPAN_HASH, FIRST, OTHER, DATE_CMP, SE, DC),
}
NAMES = tuple(ROOTS)
VIRTUAL = (
    (0x712, 3, 0xB0D, 0x8C0), (0x756, 1, 0xB0D, 0x8C0), (0x88E, 6, 0xB0D, 0x8C0),
    (0x890, 12, 0xA9C, 0x889), (0x8DE, 12, 0xA8F, 0x8C1), (0x8E1, 9, 0xAA0, 0x89E),
    (0xA93, 1, 0xA94, 0x8DA), (0xA95, 1, 0xA96, 0x8DC), (0xAA2, 1, 0xAA3, 0x8D5),
    (0xACE, 7, 0xB47, 0x8DE), (0xA2BC, 0x1D, 0xB2C, 0x890), (0xA2BC, 0x23, 0xB47, 0x8DE),
    (0xA2BD, 0x36, 0xB2C, 0x890),
)
SERVICES = Counter({0x835F: 6, 0x8178: 4, 0x8362: 4, 0x8380: 2, 0x752: 1, 0x755: 1, 0x8361: 1,
                    0x837C: 1, 0x8363: 1, 0x8177: 1, 0x714: 1})


def token(rid):
    return f"06{rid:06X}"


def bindings(core, hashes=((0x10FA, DATE), (0x2537, SPAN))):
    virtual, activate = set(), set()
    hash_owners = dict(hashes)
    slots = VIRTUAL + tuple((0xA2CE, 12, 0x6F3, rid) for rid in hash_owners)
    for caller, offset, declared, implementation in slots:
        source, site, operand = token(caller), f"IL_{offset:04X}", token(declared)
        raw = bytes.fromhex(core.site(source, site, operand)[0])
        slot, target = core.method(operand), core.method(token(implementation))
        require(raw[:-4] == bytes.fromhex("fe160400001b6f" if declared == 0x6F3 else "6f") and
                slot.name == target.name and slot.signature == target.signature and slot.flags & 0x40 and
                target.flags & 0x140 == 0x40 and target.ordinary_il() and
                target.owner == "System." + hash_owners.get(implementation, "RuntimeType"),
                "wrong local callvirt slot")
        virtual.add((CORE, source, site, operand, CORE, token(implementation), target.full_name))
    caller, site, operand = token(0x712), "IL_0023", token(0x714)
    qcall = core.method(operand)
    imports = [(flags, core.string(name), core.string(core.row(26, module)[0]))
               for i in range(1, core.counts[28] + 1)
               for flags, member, name, module in (core.row(28, i),) if member == 0x714 * 2 + 1]
    require(core.site(caller, site, operand)[0].startswith("28") and
            (qcall.flags, qcall.impl, qcall.rva) == (0x2091, 0x80, 0) and
            imports == [(0x101, "RuntimeTypeHandle_CreateInstanceForAnotherGenericParameter", "QCall")],
            "missing activation QCall")
    for rid, owner in ((0xA2D1, "GenericEqualityComparer"), (0xA306, "GenericComparer")):
        target = core.method(token(rid))
        require(target.full_name == "System.Collections.Generic." + owner + "`1::.ctor" and
                target.flags == 0x1886 and target.signature.hex() == "200001" and target.ordinary_il(),
                "wrong activation constructor")
        activate.add((CORE, caller, site, operand, CORE, token(rid), target.full_name))
    return dict(virtual_calls=virtual, activations=activate)


def type_ref(client, rid, assembly="System.Runtime"):
    scope, name, namespace = client.row(1, rid)
    expected = "System" if assembly == "System.Runtime" else "System.Collections.Generic"
    require(0 < rid < 32 and scope & 3 == 2 and client.string(namespace) == expected and
            client.string(client.row(35, scope >> 2)[6]) == assembly, "unexpected TypeRef")
    return client.string(name)


def check_member(client, row, target, element, rid):
    _, _, caller, offset, operand, *_ = row
    code = bytes.fromhex(client.site(caller, offset, operand)[0])
    require(operand.startswith("0A") and len(code) == 5, "expected an application MemberRef")
    parent, name, signature = client.row(10, int(operand[2:], 16))
    actual = client.blob(signature)
    index = parent >> 3
    if rid in (0xA2BE, 0xA2B0, 0xA2CD, 0xA2CE, 0xA303):
        require(parent & 7 == 4, "missing closed comparer type")
        spec = client.blob(client.row(27, index)[0])
        owner = "Comparer`1" if rid in (0xA2B0, 0xA303) else "EqualityComparer`1"
        require(len(spec) == 6 and spec[:2].hex() == "1512" and spec[3:5].hex() == "0111" and
                spec[2] & 3 == spec[5] & 3 == 1 and type_ref(client, spec[5] >> 2) == element and
                type_ref(client, spec[2] >> 2, "System.Collections") == owner, "wrong closed comparer")
        getter = rid in (0xA2BE, 0xA2B0)
        expected = bytes((0, 0, 0x15, 0x12, spec[2], 1, 0x13, 0)) if getter else target.signature
        opcode = 0x28 if getter else 0x6F
    else:
        require(parent & 7 == 1 and type_ref(client, index) == element, "wrong time type")
        encoded = "118454" if element == "DateOnly" else "11845c"
        expected = target.signature.replace(bytes.fromhex(encoded), bytes((0x11, (index << 2) | 1)))
        if rid == 0x10AF:
            require(actual[-1] & 3 == 1 and type_ref(client, actual[-1] >> 2) == "DateTimeKind",
                    "wrong date kind")
            expected = expected.replace(bytes.fromhex("118464"), bytes((0x11, actual[-1])))
        opcode = 0x73 if target.name == ".ctor" else 0x28
    require(code[0] == opcode and client.string(name) == target.name and actual == expected,
            "wrong call form or overload")
    return f"{opcode:02X}"


def check_edge(core, event, owners=("System.DateTime", "System.TimeSpan")):
    _, source, caller, il, argument, library, child, full_name = event.row
    target = core.method(child)
    require(source == library == CORE and full_name == target.full_name and
            (event.event == "service" or target.ordinary_il()), "wrong framework edge")
    if target.name == ".cctor":
        code = core.method(caller).code
        require(event.event == "enter" and il == "IL_0000" and code[0] == 0x7E and code[5:] == b"\x2a" and
                int.from_bytes(code[1:5], "little") == int(argument, 16) and
                (caller, argument, child) in ((token(0xA2BE), "0A001F93", token(0xA2C7)),
                                              (token(0xA2B0), "0A001F90", token(0xA2B5))) and
                core.reference(argument)[0] == "<Default>k__BackingField", "wrong field initializer")
        return
    raw, (name, signature, _) = core.site(caller, il, argument)
    if argument.startswith("2B"):
        base, _ = core.row(43, int(argument[2:], 16))
        require(base == 2 * int(child[2:], 16), "wrong MethodSpec binding")
    if caller in (token(0xA2CD), token(0xA303), token(0xA2CE)):
        require(raw.startswith("fe160400001b6f") and core.blob(core.row(27, 4)[0]).hex() == "1300" and
                target.owner in owners and name == target.name,
                "invalid constrained value call")
        if caller == token(0xA2CE):
            require(argument == token(0x6F3) and signature == "200008" and target.flags == 0xC6,
                    "wrong Object.GetHashCode override")
        else:
            equality = caller == token(0xA2CD)
            face = core.row(10, int(argument[2:], 16))[0]
            require(face & 7 == 4 and target.flags == 0x1E6 and
                    core.blob(core.row(27, face >> 3)[0]).hex() ==
                    ("1512858c011300" if equality else "1512857c011300") and
                    signature == ("2001021300" if equality else "2001081300"), "wrong interface slot")
    elif argument == token(0x714) and event.event == "enter":
        require(target.name == ".ctor" and caller == token(0x712), "wrong activation")
    else:
        require(name == target.name and signature == target.signature.hex(), "unmatched framework call")


def check_initialization(calls, services, equality):
    cctor, helper, ctor, base = ((0xA2C7, 0xA2BD, 0xA2D1, 0xA2C6) if equality else
                                (0xA2B5, 0xA2BC, 0xA306, 0xA2B4))
    projected = [cctor, 0xA81, helper, 0x890, 0x753, 0x756, 0x8DE, 0x8204, 0x712, ctor, base, 0x6ED]
    require(len(calls) == (118 if equality else 115) and services == SERVICES and
            calls[:3] == projected[:3] and [c for c in calls if c in projected and c != 0xA81] ==
            [c for c in projected if c != 0xA81] and calls.count(0xACE) == int(equality),
            "wrong initializer path, service count or activated type")


def verify_frames(frames, traces, client, caller_hash, core):
    sequence = [(name, item) for name in NAMES for _ in INPUTS for item in ROOTS[name]]
    dates = any(f.row[7] == "System.DateTime::.ctor" for f in frames)
    native = [(row[4], row[0], row[2], row[3]) for row in traces if row[2] in ("100CA", "100D9")]
    setup = [("Entry::" + name, "Entry::" + item, "100D9", "00000001")
             for name, item in sequence if item in (FIRST, OTHER)]
    require(native == ([] if dates else setup), "unexpected legacy time operation")
    expected = ((name, item) for name, item in sequence if dates or item not in (FIRST, OTHER))
    verify_comparer_frames(frames, traces, client, caller_hash, core, expected, SETUP, {DE, SE, DC, SC})


def verify_comparer_frames(frames, traces, client, caller_hash, core, expected, setup, getters):
    dispatch, initialized = [], set()
    count = 0
    for frame, (name, item) in zip(frames, expected, strict=True):
        element, root, *path = setup.get(item, item)
        entry, source, method, offset, operand, library, target, label = frame.row
        site = client.method(method).full_name
        body = core.method(target)
        require(entry == "Entry::" + name and site == "Entry::" + (item if item in setup else name) and
                source == caller_hash and library == CORE and target == token(root) and body.ordinary_il() and
                body.full_name == label and frame.outcome == "return", str(frame.row))
        opcode = check_member(client, frame.row, body, element, root)
        dispatch.extend(([site, offset, opcode, operand, entry, method],
                         [label, offset, "20000", target, entry, method]))
        calls, services = [], Counter()
        for event in frame.events():
            require(event.event in ("enter", "return", "service"), "unexpected exception or callback")
            if event.event == "return" or event.row == frame.row:
                continue
            check_edge(core, event, ("System." + element,))
            rid = int(event.row[6][2:], 16)
            if event.event == "service":
                services[rid] += 1
            else:
                calls.append(rid)
        if item in getters and item not in initialized:
            check_initialization(calls, services, root == 0xA2BE)
            initialized.add(item)
        else:
            require(calls == path and not services, "missing or extra dependency in " + name)
        count += 1 + len(calls)
    sites = {(row[0], row[1]) for row in dispatch}
    require(initialized == getters and
            [row for row in traces if tuple(row[:2]) in sites or row[2] == "20000"] == dispatch,
            "missing or extra dispatch")
    print(f"PASS {len(frames)} managed roots, {count} IL calls, {len(initialized)} closed initializers")


def reject_invalid(hosts, fx, out, caller, oracle, client, core):
    def reject(label, names, libraries):
        values, traces, frames = capture(hosts, libraries, out, caller, label, names, oracle)
        require(not frames and not traces and all(status == 5 for _, status in values.values()),
                label + " must fail before execution")

    reject("no-core", NAMES, [fx[0], fx[2]])
    reject("no-collections", NAMES[2:], fx[:2])

    # Only the NovaCLR hosts receive modified images. Use the original caller
    # and the original .NET oracle for every negative case.
    image = fx[1].read_bytes()

    def body(rid, il):
        method = core.method(token(rid))
        header = core.offset(method.rva)
        size = 1 if image[header] & 3 == 2 else 4 * (core.u16(header) >> 12)
        return header + size + il

    def cell(table, rid, offset):
        start, stride, _ = core.tables[table]
        return start + (rid - 1) * stride + offset

    mutations = (
        ("wrong-field", "DateEquals", body(0xA2C7, 21), "931f000a", "901f000a"),
        ("wrong-activation", "SpanOrder", body(0x712, 36), "14070006", "55070006"),
        ("wrong-box", "SpanHash", body(0xA2CE, 2), "0400001b", "0200001b"),
        ("wrong-prefix", "DateEquals", body(0xA2CD, 21), "0400001b", "0200001b"),
        ("wrong-interface", "DateOrder", body(0xA303, 26), "711f000a", "801b000a"),
        ("wrong-variance", "SpanOrder", cell(42, 313, 2), "2200", "2000"),
        ("wrong-virtual", "DateOrder", cell(6, 0xA303, 6), "c600", "c601"),
        ("wrong-base", "DateHash", cell(6, 0xB69, 6), "c600", "c601"),
    )
    clone = out / "invalid-comparer.dll"
    try:
        for label, name, offset, before, after in mutations:
            data = bytes.fromhex(after)
            end = offset + len(data)
            require(image[offset:end].hex() == before, "wrong mutation site")
            clone.write_bytes(image[:offset] + data + image[end:])
            reject(label, (name,), [fx[0], clone, fx[2]])
        # Leave the DateTime argument and virtual slot untouched but supply a
        # TimeSpan comparer. Sharing the same VM reference kind is insufficient.
        methods = {body.name: body.code for i in range(1, client.counts[6] + 1)
                   if (body := client.method(token(i))).owner == "Entry"}
        date, span = methods["DateHash"], methods["SpanHash"]
        source = caller.read_bytes()
        require(date[0] == span[0] == 0x28 and date[1:5] != span[1:5] and source.count(date) == 1,
                "unexpected getter site")
        pos = source.index(date) + 1
        clone.write_bytes(source[:pos] + span[1:5] + source[pos + 4:])
        values, traces, frames = capture(hosts, fx, out, clone, "wrong-receiver", ("DateHash",), oracle)
        require(not frames and not traces and all(status == 3 for _, status in values.values()),
                "mismatched comparer receiver must be rejected before execution")
    finally:
        clone.unlink(missing_ok=True)


def verify(hosts, runtime, out, source, baseline):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in images]
    require(all(digest(p) == images[p.name] for p in fx), "unexpected framework")
    caller, oracle = reference(out, "TimeComparers", source.read_text(encoding="utf-8"), NAMES)
    caller_hash = digest(caller)
    with closing(Image(caller, caller_hash)) as client, closing(Image(fx[1], CORE)) as core:
        if baseline:
            values, traces, frames = capture(baseline, fx, out, caller, "before", NAMES, oracle)
            require(not frames and all(values[n, x] == (v, 0) for n in NAMES[:2]
                                       for x, v in zip(INPUTS, oracle[n])) and
                    all(values[n, x][1] == 5 for n in NAMES[2:] for x in INPUTS) and
                    sum(row[2:4] == ["100D9", "00000013"] for row in traces) == len(INPUTS) * 2,
                    "unexpected pre-migration route")
        bound = bindings(core)
        for order, libraries in (("forward", fx), ("reverse", fx[::-1])):
            values, traces, frames = capture(hosts, libraries, out, caller, order, NAMES, oracle, **bound)
            require(all(values[n, x] == (v, 0) for n in NAMES for x, v in zip(INPUTS, oracle[n])),
                    order + " returned unexpected results")
            verify_frames(frames, traces, client, caller_hash, core)
        reject_invalid(hosts, fx, out, caller, oracle, client, core)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("--hosts", "--runtime", "--out"):
        parser.add_argument(option, required=True, type=Path)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("TimeComparers.cs"))
    parser.add_argument("--baseline", type=Path)
    opts = parser.parse_args()
    verify(opts.hosts, opts.runtime, opts.out, opts.source, opts.baseline)
