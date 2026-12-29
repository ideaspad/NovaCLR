"""Audit Comparer<T> integer and enum order on .NET 10.0.14 x64.

python -B tests/compat/bcl_audit/ordering_comparers.py --hosts HOSTS --runtime FX --out NEW
Use --source FILE for the C# fixture outside this folder. Both priority hosts
must run the same caller as the SDK oracle. With the facade registered,
all eight integer widths and signedness combinations use CoreLib IL.
"""
import argparse
from collections import Counter
from contextlib import closing
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from enum_comparers import checked_bindings as equality_bindings
from enum_comparers import check_path as check_equality
from joint_pe import Image
from list_add import COLLECTIONS
from list_add_linked import reference
from migration import require
from time_comparers import SERVICES, bindings, check_edge, check_initialization, token, type_ref


# RIDs refer only to the pinned CoreLib, never to the compiled caller.
GET, GENERIC, ENUM, EQUAL = 0xA2B0, 0xA303, 0xA2B6, 0xA2BE
TYPES = (
    ("I1", "Tiny", 0x1CFC), ("U1", "Octet", 0x0D7E),
    ("I2", "Small", 0x15C8), ("U2", "HalfWord", 0x274F),
    ("I4", "Plain", 0x165A), ("U4", "Word", 0x27E0),
    ("I8", "Wide", 0x16EC), ("U8", "Unsigned", 0x2871),
)
TAGS = {name: tag for tag, row in enumerate(TYPES, 4) for name in row[:2]}
TAGS["Other"] = TAGS["Word"]
ROOTS = {name: ((name, GET), (name, GENERIC)) for name, _, _ in TYPES}
ROOTS.update({f"E{index}": ((name, GET), (name, ENUM))
              for index, (_, name, _) in enumerate(TYPES, 1)})
ROOTS["Another"] = (("Other", GET), ("Other", ENUM))
ROOTS["Distinct"] = (("Word", GET), ("Other", GET), ("U4", GET), ("Word", GET),
                     ("U4", GET), ("I4", GET), ("Word", EQUAL), ("Word", ENUM),
                     ("Other", ENUM), ("U4", GENERIC))
NAMES = (tuple(row[0] for row in TYPES) + tuple(f"E{i}" for i in range(1, len(TYPES) + 1)) +
         ("Another", "Distinct", "Unsupported"))


def checked_bindings(core):
    result = bindings(core)
    equality = equality_bindings(core)
    result["virtual_calls"].update(equality["virtual_calls"])
    result["activations"].update(equality["activations"])
    for offset, declared, selected in ((0x43, 0xA9B, 0x888), (0x88, 0xAC7, 0x882)):
        caller, site, operand = token(0xA2BC), f"IL_{offset:04X}", token(declared)
        raw = core.site(caller, site, operand)[0]
        base, target = core.method(operand), core.method(token(selected))
        require(raw.startswith("6f") and base.owner == "System.Type" and base.flags & 0x40 and
                target.owner == "System.RuntimeType" and target.flags & 0x140 == 0x40 and
                base.name == target.name and base.signature == target.signature and target.ordinary_il(),
                "invalid enum factory resolution")
        result["virtual_calls"].add((CORE, caller, site, operand, CORE, token(selected), target.full_name))
    ctor = core.method(token(0xA2B7))
    require(ctor.full_name == "System.Collections.Generic.EnumComparer`1::.ctor" and
            ctor.flags == 0x1886 and ctor.signature.hex() == "200001" and ctor.ordinary_il(),
            "wrong enum order activation")
    origins = {row[:5] for row in result["activations"]}
    require(len(origins) == 1, "multiple activation sources")
    result["activations"].add((*origins.pop(), token(0xA2B7), ctor.full_name))
    require(core.site(token(ENUM), "IL_0002", "2B001371")[1] ==
            ("EnumCompareTo", "100102081e001e00", "0a011300") and
            core.method(token(0x8112)).code[3:15].hex() == "8c2b00001bfe162b00001b6f" and
            core.blob(core.row(27, 43)[0]).hex() == "1e00", "wrong constrained enum comparison")
    return result


def check_member(client, frame, name, root, body):
    _, _, caller, il, operand, *_ = frame.row
    raw = bytes.fromhex(client.site(caller, il, operand)[0])
    require(operand.startswith("0A") and len(raw) == 5, "expected MemberRef")
    parent, label, signature = client.row(10, int(operand[2:], 16))
    require(parent & 7 == 4, "missing closed comparer type")
    spec = client.blob(client.row(27, parent >> 3)[0])
    owner = "EqualityComparer`1" if root == EQUAL else "Comparer`1"
    require(spec[:2].hex() == "1512" and spec[2] & 3 == 1 and spec[3] == 1 and
            type_ref(client, spec[2] >> 2, "System.Collections") == owner, "wrong generic owner")
    tag = TAGS[name]
    if name == TYPES[tag - 4][0]:
        require(spec[4:] == bytes((tag,)), "wrong integral type")
    else:
        require(len(spec) == 6 and spec[4] == 0x11 and not spec[5] & 3, "missing local enum")
        rid = spec[5] >> 2
        flags, _, _, base, first, _ = client.row(2, rid)
        attrs, field, sig = client.row(4, first)
        require(client.type_name(rid) == name and flags == 0x101 and base & 3 == 1 and
                type_ref(client, base >> 2) == "Enum" and attrs == 0x606 and
                client.string(field) == "value__" and client.blob(sig) == bytes((6, tag)),
                "wrong enum definition")
    getter = root in (GET, EQUAL)
    expected = bytes((0, 0, 0x15, 0x12, spec[2], 1, 0x13, 0)) if getter else body.signature
    require(raw[0] == (0x28 if getter else 0x6F) and client.string(label) == body.name and
            client.blob(signature) == expected, "wrong comparer signature")
    return f"{raw[0]:02X}"


def check_path(core, frame, name, root, initialized):
    tag = TAGS[name]
    primitive = TYPES[tag - 4][2]
    calls, services = [], Counter()
    for event in frame.events():
        require(event.event in ("enter", "return", "service"), "unexpected event")
        if event.event == "return" or event.row == frame.row:
            continue
        _, source, caller, il, operand, target, child, label = event.row
        rid = int(child[2:], 16)
        if caller == token(GENERIC):
            raw, slot = core.site(caller, il, operand)
            parent = core.row(10, int(operand[2:], 16))[0]
            selected = core.method(child)
            require(source == target == CORE and selected.full_name == label and selected.ordinary_il() and
                    rid == primitive and selected.signature == bytes((0x20, 1, 8, tag)) and
                    selected.flags == 0x1E6 and slot == ("CompareTo", "2001081300", "") and
                    raw.startswith("fe160400001b6f") and core.blob(core.row(27, 4)[0]).hex() == "1300" and
                    parent & 7 == 4 and core.blob(core.row(27, parent >> 3)[0]).hex() == "1512857c011300",
                    "wrong closed IComparable<T> slot")
        else:
            check_edge(core, event)
        if event.event == "service":
            services[rid] += 1
            if rid == 0x8362 and root == ENUM:
                spec = int(operand[2:], 16)
                require(operand.startswith("2B") and core.blob(core.row(43, spec)[1]) == bytes((10, 2, 5, tag)),
                        "wrong signed enum cast")
        else:
            calls.append(rid)
    if root == GET:
        if name in initialized:
            require(not calls and not services, "repeated initialization")
        elif name == TYPES[tag - 4][0]:
            check_initialization(calls, services, False)
        else:
            path = [0xA2B5, 0xA2BC, 0x890, 0x753, 0x756, 0x8DE, 0x8204, 0x888, 0x8152,
                    0x882, 0x8170, 0x6FD, 0x712, 0xA2B7, 0xA2B4, 0x6ED]
            require(len(calls) == 136 and [c for c in calls if c in path] == path and services == SERVICES,
                    "wrong enum comparer activation")
        initialized.add(name)
    elif root == GENERIC:
        require(calls == [primitive] and not services, "missing constrained CompareTo body")
    else:
        get_type = [0x6EB, 0x6FC, 0x8166, 0x5E0]
        expected = Counter({0x835F: 2, 0x8361: 2, 0x811B: 3, 0x8159: 1, 0x8362: 0 if tag == 5 else 2})
        require(calls == [0x8112, 0x500, *get_type, *get_type, 0xB36, 0xB35, 0x8114, 0x8114,
                          0x4D0, 0x5E0, primitive] and services == expected, "wrong enum comparison path")
    return len(calls) + 1, sum(services.values())


def verify_frames(frames, traces, client, caller_hash, core):
    sequence = ((entry, *route) for entry in ROOTS for _ in INPUTS for route in ROOTS[entry])
    initialized, equality, dispatch = set(), set(), []
    calls = services = 0
    for frame, (entry, name, root) in zip(frames, sequence, strict=True):
        method, source, caller, site, operand, library, target, label = frame.row
        body = core.method(target)
        require(method == "Entry::" + entry == client.method(caller).full_name and
                source == caller_hash and library == CORE and frame.outcome == "return" and
                target == token(root) and label == body.full_name and body.ordinary_il(), str(frame.row))
        opcode = check_member(client, frame, name, root, body)
        dispatch.extend(([method, site, opcode, operand, method, caller],
                         [label, site, "20000", target, method, caller]))
        if root == EQUAL:
            managed, vm = check_equality(core, frame, name, root, equality)
        else:
            managed, vm = check_path(core, frame, name, root, initialized)
        calls += managed
        services += vm
    controls = {(row[0], row[1]): row[2] for row in traces if row[2] == "10079"}
    expected = Counter({("Entry::Distinct", "10079"): len(INPUTS)})
    observed = Counter((row[0], row[2]) for row in traces if row[2] in controls.values())
    require(observed == expected and
            all(row[2] in ("28", "6F", controls[tuple(row[:2])]) and row[0] == row[4]
                for row in traces if tuple(row[:2]) in controls) and
            [row for row in traces if tuple(row[:2]) not in controls] == dispatch, "extra or missing dispatch")
    require(initialized == set(TAGS) and equality == {"Word"}, "wrong closed fields")
    print(f"PASS {len(frames)} roots, {len(initialized)} order fields, {calls} IL calls, {services} services")


def reject_invalid(hosts, fx, out, caller, oracle, client, core):
    def reject(label, name, status, app=caller, images=fx):
        results, dispatch, frames = capture(hosts, images, out, app, label, (name,), oracle)
        require(not dispatch and not frames and all(code == status for _, code in results.values()),
                label + " must reject before execution")

    original, runtime = caller.read_bytes(), fx[1].read_bytes()
    clone = out / "invalid-order.dll"

    def patch(data, pos, before, after):
        end = pos + len(before)
        require(len(before) == len(after) and data[pos:end] == before, "bad mutation site")
        clone.write_bytes(data[:pos] + after + data[end:])

    # Only the NovaCLR hosts see these private copies. A receiver mismatch
    # must fail even when both underlying types have identical width and sign.
    try:
        bodies = {m.name: m.code for i in range(1, client.counts[6] + 1)
                  if (m := client.method(token(i))).owner == "Entry"}
        for label, use, other in (("same-storage", "E6", "Another"), ("wrong-sign", "I2", "U2"),
                                  ("wrong-width", "I8", "U4"), ("enum-as-integer", "U4", "E6")):
            code, replacement = bodies[use], bodies[other]
            require(code[0] == replacement[0] == 0x28 and original.count(code) == 1, "wrong getter")
            patch(original, original.index(code) + 1, code[1:5], replacement[1:5])
            reject(label, use, 3, app=clone)
        cases = (("wrong-variable", "U1", GENERIC, 21, "0400001b", "2b00001b"),
                 ("wrong-helper", "E3", ENUM, 3, "7113002b", "7213002b"),
                 ("wrong-box", "E7", 0x8112, 4, "2b00001b", "0400001b"),
                 ("wrong-width-borrow", "E1", 0x500, 0xBE, "1101002b", "1201002b"),
                 ("wrong-signed-borrow", "E6", 0x500, 0x113, "e500002b", "3600002b"))
        for label, name, rid, offset, before, after in cases:
            header = core.offset(core.method(token(rid)).rva)
            size = 1 if runtime[header] & 3 == 2 else 4 * (core.u16(header) >> 12)
            patch(runtime, header + size + offset, bytes.fromhex(before), bytes.fromhex(after))
            reject(label, name, 5, images=[fx[0], clone, fx[2]])
    finally:
        clone.unlink(missing_ok=True)


def verify(hosts, runtime, out, source):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    # Resolve the facade even when it was loaded before its implementation.
    fx = [runtime / name for name in reversed(images)]
    require(all(digest(path) == images[path.name] for path in fx), "unexpected framework")
    caller, oracle = reference(out, "OrderingComparers", source.read_text(encoding="utf-8"), NAMES)
    caller_hash = digest(caller)
    with closing(Image(caller, caller_hash)) as client, closing(Image(fx[1], CORE)) as core:
        approved = checked_bindings(core)
        positive = tuple(name for name in NAMES if name != "Unsupported")
        values, traces, frames = capture(hosts, fx, out, caller, "order", positive, oracle, **approved)
        require(all(values[n, x] == (v, 0) for n in positive for x, v in zip(INPUTS, oracle[n])),
                "wrong ordering result")
        verify_frames(frames, traces, client, caller_hash, core)
        rejected, traces, frames = capture(hosts, fx, out, caller, "bool", ("Unsupported",), oracle)
        require(not traces and not frames and all(code == 5 for _, code in rejected.values()),
                "unsupported comparison reached execution")
        reject_invalid(hosts, fx, out, caller, oracle, client, core)
        print("PASS order identities, signedness, constrained dispatch and rejection cases")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("--hosts", "--runtime", "--out"):
        parser.add_argument(option, required=True, type=Path)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("OrderingComparers.cs"))
    options = parser.parse_args()
    verify(options.hosts, options.runtime, options.out, options.source)
