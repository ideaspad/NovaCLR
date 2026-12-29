"""Audit application structs passed through the original .NET 10.0.14 comparer IL.

python -B tests/compat/bcl_audit/value_comparers.py --hosts HOSTS --runtime FX --out NEW
Use --source PATH for an external ValueComparers.cs and --baseline OLD for the
pre-migration pair of priority hosts.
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
from time_comparers import bindings, check_edge, check_initialization, token, type_ref


# Framework RIDs are valid only in the hash-checked CoreLib. Application
# MethodDefs are resolved from signatures, InterfaceImpl and MethodImpl.
EQ, ORDER, EQUALS, COMPARE, HASH = 0xA2BE, 0xA2B0, 0xA2CD, 0xA303, 0xA2CE
K, A, L, G = "Key", "Alternate", "Label", "Guard"
ROOTS = {
    "Equal": ((K, EQ), (K, EQUALS)),
    "Order": ((K, ORDER), (K, COMPARE)),
    "Hash": ((K, EQ), (K, HASH)),
    "Explicit": ((A, EQ), (A, ORDER), (A, COMPARE), (A, EQUALS), (A, HASH)),
    "Identity": ((K, ORDER), (K, ORDER), (A, EQ), (A, EQ), (K, EQ), (A, EQ), (A, ORDER), (K, ORDER)),
    "Both": ((K, EQ), (K, HASH), (A, EQ), (A, HASH)),
    "References": ((L, EQ), (L, EQUALS), (L, HASH)),
    "Caught": ((G, ORDER), (G, COMPARE)),
}
NAMES = tuple(ROOTS)
SLOTS = {
    EQUALS: ("Equals", "IL_0013", "0A001B80", "2001021300", "1512858c011300"),
    COMPARE: ("CompareTo", "IL_0013", "0A001F71", "2001081300", "1512857c011300"),
    HASH: ("GetHashCode", "IL_000C", "060006F3", "200008", None),
}


def unique(items):
    items = list(items)
    require(len(items) == 1, f"expected one match, got {items}")
    return items[0]


def definition(client, owner):
    rid = unique(i for i in range(1, client.counts[2] + 1) if client.type_name(i) == owner)
    flags, _, _, base, *_ = client.row(2, rid)
    require(0 < rid < 32 and flags & 0x1A0 == 0x100 and base & 3 == 1 and
            type_ref(client, base >> 2) == "ValueType", "expected a sealed application struct")
    return rid


def face(client, rid, equality):
    candidates = []
    for i in range(1, client.counts[9] + 1):
        owner, encoded = client.row(9, i)
        if owner != rid or encoded & 3 != 2:
            continue
        spec = client.blob(client.row(27, encoded >> 2)[0])
        if len(spec) == 6 and spec[:2].hex() == "1512" and spec[2] & 3 == 1 and \
                spec[3:] == bytes((1, 0x11, rid << 2)) and \
                type_ref(client, spec[2] >> 2) == ("IEquatable`1" if equality else "IComparable`1"):
            candidates.append((i, encoded))
    return unique(candidates)


def implementation(client, owner, wrapper):
    rid = definition(client, owner)
    name, _, _, declaration, _ = SLOTS[wrapper]
    _, coded = face(client, rid, wrapper != COMPARE)
    signature = (bytes.fromhex("200008") if wrapper == HASH else
                 bytes((0x20, 1, 2 if wrapper == EQUALS else 8, 0x11, rid << 2)))
    if owner == A and wrapper != HASH:
        matches = []
        for row in range(1, client.counts[25] + 1):
            declaring, body, slot = client.row(25, row)
            if declaring != rid or not slot & 1:
                continue
            parent, label, sig = client.row(10, slot >> 1)
            if parent == ((coded >> 2) << 3 | 4):
                require(not body & 1 and client.string(label) == name and client.blob(sig).hex() == declaration,
                        "wrong explicit interface declaration")
                matches.append(token(body >> 1))
        selected = unique(matches)
        expected_flags = 0x1E1
    else:
        selected = unique(token(i) for i in range(1, client.counts[6] + 1)
                          if client.method(token(i)).full_name == owner + "::" + name)
        expected_flags = 0xC6 if wrapper == HASH else 0x1E6
    target = client.method(selected)
    require(target.owner == owner and target.signature == signature and target.flags == expected_flags and
            target.ordinary_il(), "wrong concrete value implementation")
    return selected


def verify_bindings(client, app_hash, core):
    options = bindings(core)
    options["virtual_calls"] = {row for row in options["virtual_calls"] if row[1] != token(HASH)}
    options["constrained_calls"] = set()
    targets = {}
    for route in ROOTS.values():
        for owner, wrapper in route:
            if wrapper not in SLOTS or (owner, wrapper) in targets:
                continue
            name, il, operand, sig, face_spec = SLOTS[wrapper]
            raw, reference_info = core.site(token(wrapper), il, operand)
            require(raw.startswith("fe160400001b6f") and core.blob(core.row(27, 4)[0]).hex() == "1300" and
                    reference_info == (name, sig, ""), "wrong constrained. !0 declaration")
            selected = implementation(client, owner, wrapper)
            row = (CORE, token(wrapper), il, operand, app_hash, selected, client.method(selected).full_name)
            if wrapper == HASH:
                require(core.method(operand).owner == "System.Object" and core.method(operand).flags == 0x1C6,
                        "expected Object.GetHashCode")
                options["constrained_calls"].add(row)
            else:
                parent = core.row(10, int(operand[2:], 16))[0]
                require(parent & 7 == 4 and core.blob(core.row(27, parent >> 3)[0]).hex() == face_spec,
                        "wrong generic interface")
            targets[owner, wrapper] = row
    return options, targets


def member(client, row, body, owner, wrapper):
    _, _, caller, offset, operand, *_ = row
    code = bytes.fromhex(client.site(caller, offset, operand)[0])
    require(operand.startswith("0A") and len(code) == 5, "expected application MemberRef")
    parent, name, signature = client.row(10, int(operand[2:], 16))
    require(parent & 7 == 4, "missing comparer TypeSpec")
    spec = client.blob(client.row(27, parent >> 3)[0])
    base = "Comparer`1" if wrapper in (ORDER, COMPARE) else "EqualityComparer`1"
    require(len(spec) == 6 and spec[:2].hex() == "1512" and spec[2] & 3 == 1 and
            type_ref(client, spec[2] >> 2, "System.Collections") == base and
            spec[3:] == bytes((1, 0x11, definition(client, owner) << 2)), "wrong comparer instantiation")
    getter = wrapper in (EQ, ORDER)
    expected = bytes((0, 0, 0x15, 0x12, spec[2], 1, 0x13, 0)) if getter else body.signature
    require(code[0] == (0x28 if getter else 0x6F) and client.string(name) == body.name and
            client.blob(signature) == expected, "wrong comparer signature")
    return f"{code[0]:02X}"


def check_getter(frame, core, first, equality):
    if not first:
        require(not frame.children, "initializer ran twice for the same closed type")
        return
    calls, services = [], Counter()
    for event in frame.events():
        require(event.event in ("enter", "return", "service"), "unexpected initializer event")
        if event.event == "return" or event.row == frame.row:
            continue
        check_edge(core, event)
        rid = int(event.row[6][2:], 16)
        if event.event == "service":
            services[rid] += 1
        else:
            calls.append(rid)
    check_initialization(calls, services, equality)


def check_lengths(frame, wrapper, client, app_hash, core, dispatch):
    require(len(frame.children) == (2 if wrapper == EQUALS else 1), "missing string length")
    for nested in frame.children:
        entry, source, method, offset, operand, library, target, label = nested.row
        require(source == app_hash and method == frame.row[6] and operand.startswith("0A") and
                library == CORE and target == token(0x9E2) and label == "System.String::get_Length" and
                core.method(target).full_name == label and core.method(target).ordinary_il() and
                nested.outcome == "return" and not nested.children, "unexpected nested call")
        code, _ = client.site(method, offset, operand)
        parent, name, signature = client.row(10, int(operand[2:], 16))
        require(code.startswith("6f") and parent & 7 == 1 and type_ref(client, parent >> 3) == "String" and
                client.string(name) == "get_Length" and client.blob(signature).hex() == "200008",
                "wrong nested declaration")
        dispatch.extend(([frame.row[7], offset, "6F", operand, entry, method],
                         [label, offset, "20000", target, entry, method]))


def verify_frames(frames, traces, client, app_hash, core, targets):
    expected = ((name, x, *pair) for name in NAMES for x in INPUTS for pair in ROOTS[name])
    initialized, dispatch = set(), []
    counts = Counter()
    for frame, (name, x, owner, root) in zip(frames, expected, strict=True):
        entry, source, method, offset, operand, library, target, label = frame.row
        site = client.method(method)
        body = core.method(target)
        unwind = owner == G and root == COMPARE and x == 0
        require(entry == site.full_name == "Entry::" + name and site.ordinary_il() and source == app_hash and
                library == CORE and target == token(root) and body.ordinary_il() and body.full_name == label and
                frame.outcome == ("unwind" if unwind else "return"), str(frame.row))
        opcode = member(client, frame.row, body, owner, root)
        dispatch.append([entry, offset, opcode, operand, entry, method])
        if root in (EQ, ORDER):
            check_getter(frame, core, (owner, root) not in initialized, root == EQ)
            initialized.add((owner, root))
        else:
            selected = unique(frame.children)
            require(selected.row == (entry, *targets[owner, root]) and selected.outcome == frame.outcome,
                    "wrong constrained implementation")
            if unwind:
                event = unique(selected.children)
                il = event.row[3]
                require(event.event == "throw" and event.row == (
                    entry, app_hash, selected.row[6], il, "00000000", *selected.row[5:]) and
                    client.method(selected.row[6]).code[int(il[3:], 16)] == 0x7A, "missing application throw")
            elif owner == L:
                check_lengths(selected, root, client, app_hash, core, dispatch)
            else:
                require(not selected.children, "unexpected application dependency")
        dispatch.append([label, offset, "20001" if unwind else "20000", target, entry, method])
        counts.update(event.event for event in frame.events())
    sites = {tuple(row[:2]) for row in dispatch}
    require([row for row in traces if tuple(row[:2]) in sites or row[2] in ("20000", "20001")] == dispatch,
            "missing or extra dispatch")
    extras = Counter((row[0], row[2], row[3]) for row in traces if row[2].startswith("100"))
    require(extras == Counter({("Entry::Explicit", "10079", "00000000"): len(INPUTS),
                               ("Label::Equals", "10079", "00000000"): len(INPUTS),
                               ("Entry::References", "1006A", "00000000"): len(INPUTS) * 2,
                               ("Guard::CompareTo", "1001B", "00000000"): 1}), "unexpected native route")
    print(f"PASS {len(frames)} managed roots, {len(initialized)} closed initializers, {dict(counts)}")


def reject_invalid(hosts, fx, out, caller, oracle, client):
    def reject(label, names, libraries, image=caller, expected=5):
        values, traces, frames = capture(hosts, libraries, out, image, label, names, oracle)
        require(not frames and not traces and all(status == expected for _, status in values.values()),
                label + " must fail before execution")

    reject("no-core", NAMES, [fx[0], fx[2]])
    reject("no-collections", NAMES, fx[:2])
    # Modify only private copies of the caller, never the reference input.
    data = caller.read_bytes()
    clone = out / "invalid-value.dll"

    def patch(table, row, column, before, after):
        base, stride, widths = client.tables[table]
        offset = base + (row - 1) * stride + sum(widths[:column])
        size = widths[column]
        require(int.from_bytes(data[offset:offset + size], "little") == before, "wrong mutation site")
        clone.write_bytes(data[:offset] + after.to_bytes(size, "little") + data[offset + size:])

    def method(owner, name):
        return unique(i for i in range(1, client.counts[6] + 1)
                      if client.method(token(i)).full_name == owner + "::" + name)

    def explicit(wrapper):
        body = int(implementation(client, A, wrapper), 16) & 0xFFFFFF
        row = unique(i for i in range(1, client.counts[25] + 1) if client.row(25, i)[1] == body << 1)
        return row, body << 1

    try:
        row, key = face(client, definition(client, K), True)
        _, alternate = face(client, definition(client, A), True)
        patch(9, row, 1, key, alternate)
        reject("wrong-closure", ("Equal", "Identity"), fx, clone)
        patch(6, method(K, "Equals"), 2, 0x1E6, 0x86)
        reject("nonvirtual-equals", ("Equal", "Identity"), fx, clone)
        patch(6, method(K, "GetHashCode"), 2, 0xC6, 0x1C6)
        reject("wrong-hash-slot", ("Hash",), fx, clone)
        order, compare_body = explicit(COMPARE)
        equality, equals_body = explicit(EQUALS)
        patch(25, order, 1, compare_body, method(A, "CompareTo") << 1)
        reject("wrong-body", ("Explicit",), fx, clone)
        patch(25, equality, 1, equals_body, method(K, "Equals") << 1)
        reject("wrong-owner", ("Explicit",), fx, clone)
        # The getter for equality runs before the ordering getter. Duplicate
        # the entire valid implementation so the binder sees two matches.
        start, stride, _ = client.tables[25]
        src = start + (equality - 1) * stride
        dst = start + (order - 1) * stride
        clone.write_bytes(data[:dst] + data[src:src + stride] + data[dst + stride:])
        reject("duplicate-slot", ("Explicit",), fx, clone)

        # Use a valid getter for the other struct, leaving the hash receiver
        # signature unchanged. A shared VM kind cannot prove receiver identity.
        getter = client.method(token(method("Entry", "Hash"))).code
        both = client.method(token(method("Entry", "Both"))).code
        calls = [both[i:i + 5] for i, op in enumerate(both) if op == 0x28 and both[i + 4:i + 5] == b"\x0a"]
        require(len(calls) == 2 and calls[0] != calls[1] and getter.count(calls[0]) == data.count(getter) == 1,
                "unexpected getter shape")
        clone.write_bytes(data.replace(getter, getter.replace(*calls)))
        reject("wrong-receiver", ("Hash",), fx, clone, expected=3)
    finally:
        clone.unlink(missing_ok=True)


def verify(hosts, runtime, out, source, baseline):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in images]
    require(all(digest(p) == images[p.name] for p in fx), "unexpected framework")
    caller, oracle = reference(out, "ValueComparers", source.read_text(encoding="utf-8"), NAMES)
    caller_hash = digest(caller)
    with closing(Image(caller, caller_hash)) as client, closing(Image(fx[1], CORE)) as core:
        if baseline:
            values, traces, frames = capture(baseline, fx, out, caller, "before", NAMES, oracle)
            require(not frames and not traces and all(status == 5 for _, status in values.values()),
                    "unexpected pre-migration route")
        options, targets = verify_bindings(client, caller_hash, core)
        for order, libraries in (("forward", fx), ("reverse", fx[::-1])):
            values, traces, frames = capture(hosts, libraries, out, caller, order, NAMES, oracle, **options)
            require(all(values[n, x] == (v, 0) for n in NAMES for x, v in zip(INPUTS, oracle[n])),
                    order + " returned unexpected results")
            verify_frames(frames, traces, client, caller_hash, core, targets)
        reject_invalid(hosts, fx, out, caller, oracle, client)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("--hosts", "--runtime", "--out"):
        parser.add_argument(option, required=True, type=Path)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("ValueComparers.cs"))
    parser.add_argument("--baseline", type=Path)
    opts = parser.parse_args()
    verify(opts.hosts, opts.runtime, opts.out, opts.source, opts.baseline)
