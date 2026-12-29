"""Verify closed enum equality on .NET 10.0.14 x64.

python -B tests/compat/bcl_audit/enum_comparers.py --hosts HOSTS --runtime FX --out NEW
Use --source PATH for an external EnumComparers.cs and --baseline OLD for an
optional pair of pre-migration priority hosts.
"""
import argparse
from collections import Counter
from contextlib import closing
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from joint_pe import Image
from list_add import COLLECTIONS
from list_add_linked import reference
from migration import require
from time_comparers import SERVICES, bindings, check_edge, token, type_ref


# RIDs apply only after checking the pinned CoreLib image. The caller's
# TypeDefs, MemberRefs and method bodies are read from its own PE.
DEFAULT, EQUAL, HASH = 0xA2BE, 0xA2E7, 0xA2ED
TYPES = (
    ("Tiny", "Tiny", 4, 0x1CFF), ("Octet", "Octet", 5, 0x0D81),
    ("Short", "Signed", 6, 0x15CB), ("UShort", "HalfWord", 7, 0x2752),
    ("Int", "Plain", 8, 0x165D), ("UInt", "Word", 9, 0x27E3),
    ("Long", "Wide", 10, 0x16EF), ("ULong", "Unsigned", 11, 0x2874),
    ("Another", "Another", 9, 0x27E3),
)
TAGS = {name: (tag, primitive) for _, name, tag, primitive in TYPES}
ROOTS = {prefix + suffix: ((name, DEFAULT), (name, method))
         for prefix, name, _, _ in TYPES for suffix, method in (("Equal", EQUAL), ("Hash", HASH))
         if not (name == "Another" and method == EQUAL)}
ROOTS["Identity"] = tuple((name, DEFAULT) for name in
                          ("Word", "Another", "Word", "Another", "Plain", "Unsigned")) + (("Word", HASH),)
NAMES = tuple(ROOTS)
SLOTS = (
    (0xA2BD, 0x5B, 0xA9B, 0x888), (0xA2BD, 0xA0, 0xAC7, 0x882), (0x8170, 10, 0xB0D, 0x8C0),
    (0x8111, 8, 0x6F0, 0x4FE), (HASH, 2, 0x6F3, 0x4FF),
)


def checked_bindings(core):
    approved = bindings(core)
    virtual = {r for r in approved["virtual_calls"] if r[1] not in (token(0xA2CE), token(0xA2BC))}
    for caller, offset, declared, selected in SLOTS:
        method, site, operand = token(caller), f"IL_{offset:04X}", token(declared)
        raw = bytes.fromhex(core.site(method, site, operand)[0])
        prefix = b""
        if selected in (0x4FE, 0x4FF):
            var, expected = (43, "1e00") if selected == 0x4FE else (4, "1300")
            require(core.blob(core.row(27, var)[0]).hex() == expected, "wrong constrained variable")
            prefix = b"\xfe\x16" + (0x1B000000 | var).to_bytes(4, "little")
        slot, target = core.method(operand), core.method(token(selected))
        require(raw[:-4] == prefix + b"\x6f" and slot.signature == target.signature and
                slot.name == target.name and slot.flags & 0x40 and target.flags & 0x140 == 0x40 and
                slot.owner == ("System.Object" if prefix else "System.Type") and
                target.owner == ("System.Enum" if prefix else "System.RuntimeType") and target.ordinary_il(),
                "wrong enum virtual resolution")
        virtual.add((CORE, method, site, operand, CORE, token(selected), target.full_name))
    # The existing binder validates the QCall import and its actual call site.
    origins = {row[:5] for row in approved["activations"]}
    ctor = core.method(token(0xA2EA))
    require(len(origins) == 1 and ctor.full_name == "System.Collections.Generic.EnumEqualityComparer`1::.ctor"
            and ctor.flags == 0x1886 and ctor.signature.hex() == "200001" and ctor.ordinary_il(),
            "wrong enum comparer constructor")
    require(core.site(token(EQUAL), "IL_0002", "2B001372")[1] ==
            ("EnumEquals", "100102021e001e00", "0a011300") and
            core.method(token(0x8111)).code[3:8] == bytes.fromhex("8c2b00001b"),
            "wrong closed EnumEquals or box")
    primitive = core.method(token(0x8159))
    require((primitive.full_name, primitive.flags, primitive.impl, primitive.rva) ==
            ("System.Runtime.CompilerServices.MethodTable::GetPrimitiveCorElementType", 0x86, 0x1000, 0),
            "wrong primitive tag internal call")
    return dict(virtual_calls=virtual, activations={(*origins.pop(), token(0xA2EA), ctor.full_name)})


def definition(client, name):
    rows = [r for r in range(1, client.counts[2] + 1) if client.type_name(r) == name]
    require(len(rows) == 1 and 0 < rows[0] < 32, "missing or duplicate enum")
    rid = rows[0]
    flags, _, _, base, first, _ = client.row(2, rid)
    attributes, field, sig = client.row(4, first)
    require(flags == 0x101 and base & 3 == 1 and type_ref(client, base >> 2) == "Enum" and
            attributes == 0x606 and client.string(field) == "value__" and
            client.blob(sig) == bytes((6, TAGS[name][0])), "invalid enum declaration")
    return rid


def check_member(client, frame, body, name, root):
    _, _, caller, il, operand, *_ = frame.row
    raw = bytes.fromhex(client.site(caller, il, operand)[0])
    require(operand.startswith("0A") and len(raw) == 5, "expected comparer MemberRef")
    parent, label, sig = client.row(10, int(operand[2:], 16))
    require(parent & 7 == 4, "missing comparer TypeSpec")
    spec = client.blob(client.row(27, parent >> 3)[0])
    require(len(spec) == 6 and spec[:2].hex() == "1512" and spec[2] & 3 == 1 and
            type_ref(client, spec[2] >> 2, "System.Collections") == "EqualityComparer`1" and
            spec[3:] == bytes((1, 0x11, definition(client, name) << 2)), "wrong enum type argument")
    expected = bytes((0, 0, 0x15, 0x12, spec[2], 1, 0x13, 0)) if root == DEFAULT else body.signature
    require(raw[0] == (0x28 if root == DEFAULT else 0x6F) and client.string(label) == body.name and
            client.blob(sig) == expected, "wrong enum call signature")
    return f"{raw[0]:02X}"


def check_path(core, frame, name, root, initialized):
    calls, services = [], Counter()
    tag, primitive = TAGS[name]
    for event in frame.events():
        require(event.event in ("enter", "return", "service"), "unexpected enum event")
        if event.event == "return" or event.row == frame.row:
            continue
        check_edge(core, event)
        rid = int(event.row[6][2:], 16)
        if event.event == "enter":
            calls.append(rid)
        else:
            services[rid] += 1
            if root != DEFAULT and rid == 0x8362:
                spec = int(event.row[4][2:], 16)
                effective = tag if root == HASH else tag | 1
                require(event.row[4].startswith("2B") and
                        core.blob(core.row(43, spec)[1]) == bytes((10, 2, 5, effective)),
                        "wrong raw data reinterpretation")
    if root == DEFAULT and name in initialized:
        require(not calls and not services, "repeated enum comparer initialization")
    elif root == DEFAULT:
        path = [0xA2C7, 0xA2BD, 0x890, 0x753, 0x756, 0xACE, 0x8DE, 0x8204, 0x888, 0x8152,
                0x882, 0x8170, 0x6FD, 0x712, 0xA2EA, 0xA2C6, 0x6ED]
        require(len(calls) == 139 and [c for c in calls if c in path] == path and services == SERVICES,
                "wrong enum comparer activation")
        initialized.add(name)
    elif root == HASH:
        expected = Counter({0x8361: 1, 0x811B: 1, 0x8159: 1, 0x8362: int(tag != 5)})
        require(calls == [0x4FF, 0x8114, 0x4D0, 0x5E0, primitive] and services == expected,
                "wrong primitive hash path")
    else:
        get_type = [0x6EB, 0x6FC, 0x8166, 0x5E0]
        expected = Counter({0x835F: 2, 0x8361: 2, 0x811B: 3, 0x8159: 1, 0x8362: 2 if tag >= 6 else 0})
        require(calls == [0x8111, 0x4FE, *get_type, *get_type, 0xB36, 0xB35, 0x8114, 0x8114, 0x4D0, 0x5E0]
                and services == expected, "wrong boxed enum equality path")
    return len(calls) + 1, sum(services.values())


def verify_frames(frames, traces, client, caller_hash, core):
    sequence = ((entry, *route) for entry in NAMES for _ in INPUTS for route in ROOTS[entry])
    initialized, dispatch = set(), []
    calls = services = 0
    for frame, (method, name, root) in zip(frames, sequence, strict=True):
        entry, source, caller, il, operand, library, target, label = frame.row
        body = core.method(target)
        require(entry == "Entry::" + method == client.method(caller).full_name and source == caller_hash and
                library == CORE and target == token(root) and body.ordinary_il() and
                body.full_name == label and frame.outcome == "return", str(frame.row))
        opcode = check_member(client, frame, body, name, root)
        dispatch.extend(([entry, il, opcode, operand, entry, caller], [label, il, "20000", target, entry, caller]))
        managed, vm = check_path(core, frame, name, root, initialized)
        calls += managed
        services += vm
    gc = {(row[0], row[1]) for row in traces if row[2] == "10079"}
    require(len(gc) == 1 and sum(row[2] == "10079" for row in traces) == len(INPUTS) and
            all(row[0] == row[4] == "Entry::Identity" and row[2] in ("28", "10079")
                for row in traces if tuple(row[:2]) in gc) and
            [row for row in traces if tuple(row[:2]) not in gc] == dispatch, "missing or extra dispatch")
    require(initialized == set(TAGS), "wrong set of closed fields")
    print(f"PASS {len(frames)} roots, {len(initialized)} initializers, {calls} IL calls, {services} services")


def reject_invalid(hosts, fx, out, caller, oracle, client, core):
    def reject(label, names, libraries=fx, app=caller, status=5):
        results, dispatch, frames = capture(hosts, libraries, out, app, label, names, oracle)
        require(not dispatch and not frames and all(code == status for _, code in results.values()),
                label + " must fail before execution")

    reject("no-core", NAMES, [fx[0], fx[2]])
    reject("no-collections", NAMES, fx[:2])
    original, runtime = caller.read_bytes(), fx[1].read_bytes()
    clone = out / "invalid-enum.dll"

    def cell(image, table, row, column):
        start, stride, widths = image.tables[table]
        require(widths[column] == 2, "unexpected metadata column size")
        return start + (row - 1) * stride + sum(widths[:column])

    def body(rid, offset):
        header = core.offset(core.method(token(rid)).rva)
        size = 1 if runtime[header] & 3 == 2 else 4 * (core.u16(header) >> 12)
        return header + size + offset

    def patch(data, offset, before, after):
        end = offset + len(before)
        require(len(before) == len(after) and data[offset:end] == before, "wrong mutation site")
        clone.write_bytes(data[:offset] + after + data[end:])

    # Only the NovaCLR hosts receive these private PE copies. In particular,
    # the reference CLR never loads a modified application or framework.
    try:
        methods = {m.name: m.code for i in range(1, client.counts[6] + 1)
                   if (m := client.method(token(i))).owner == "Entry"}
        for label, replacement in (("same-storage", "AnotherHash"), ("wrong-sign", "IntHash"),
                                   ("wrong-width", "LongHash")):
            code, other = methods["UIntHash"], methods[replacement]
            require(code[0] == other[0] == 0x28 and code[1:5] != other[1:5] and original.count(code) == 1,
                    "wrong comparer receiver mutation")
            patch(original, original.index(code) + 1, code[1:5], other[1:5])
            reject(label, ("UIntHash",), app=clone, status=3)
        first = client.row(2, definition(client, "Tiny"))[4]
        patch(original, cell(client, 4, first, 0), b"\x06\x06", b"\x06\x00")
        reject("invalid-backing", ("TinyEqual", "TinyHash"), app=clone)
        bad_core = (
            ("type-constraint", "OctetEqual", cell(core, 42, 940, 1), "1800", "1000"),
            ("method-constraint", "IntEqual", cell(core, 42, 3972, 1), "1800", "1000"),
            ("wrong-template", "ShortHash", body(0xA2BD, 168), "a60a0002", "a20a0002"),
            ("wrong-parent", "UShortHash", body(0x882, 46), "9b01002b", "2c00002b"),
            ("wrong-box", "UIntEqual", body(0x8111, 4), "2b00001b", "0400001b"),
            ("wrong-prefix", "LongHash", body(HASH, 4), "0400001b", "2b00001b"),
            ("wrong-raw-type", "TinyHash", body(0x4FF, 125), "1101002b", "1201002b"),
            ("wrong-raw-field", "TinyHash", body(0x8114, 7), "f7150004", "ef050004"),
        )
        for label, name, offset, before, after in bad_core:
            patch(runtime, offset, bytes.fromhex(before), bytes.fromhex(after))
            reject(label, (name,), [fx[0], clone, fx[2]])
    finally:
        clone.unlink(missing_ok=True)


def verify(hosts, runtime, out, source, baseline):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in images]
    require(all(digest(p) == images[p.name] for p in fx), "unexpected framework")
    caller, oracle = reference(out, "EnumComparers", source.read_text(encoding="utf-8"), NAMES)
    caller_hash = digest(caller)
    with closing(Image(caller, caller_hash)) as client, closing(Image(fx[1], CORE)) as core:
        if baseline:
            values, traces, frames = capture(baseline, fx, out, caller, "before", NAMES, oracle)
            require(not traces and not frames and all(code == 5 for _, code in values.values()),
                    "unexpected pre-migration route")
        approved = checked_bindings(core)
        for label, libraries in (("forward", fx), ("reverse", fx[::-1])):
            values, traces, frames = capture(hosts, libraries, out, caller, label, NAMES, oracle, **approved)
            require(all(values[n, x] == (v, 0) for n in NAMES for x, v in zip(INPUTS, oracle[n])),
                    label + " result mismatch")
            verify_frames(frames, traces, client, caller_hash, core)
        reject_invalid(hosts, fx, out, caller, oracle, client, core)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("--hosts", "--runtime", "--out"):
        parser.add_argument(option, required=True, type=Path)
    parser.add_argument("--source", default=Path(__file__).with_name("EnumComparers.cs"), type=Path)
    parser.add_argument("--baseline", type=Path)
    opts = parser.parse_args()
    verify(opts.hosts, opts.runtime, opts.out, opts.source, opts.baseline)
