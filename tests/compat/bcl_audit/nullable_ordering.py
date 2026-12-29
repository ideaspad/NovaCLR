"""Audit closed nullable ordering and its conditional primitive comparer calls.

python -B tests/compat/bcl_audit/nullable_ordering.py --hosts HOSTS --runtime FX --out NEW
Pass --source FILE if NullableOrdering.cs is stored separately.
"""
import argparse
from collections import Counter
from contextlib import closing
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from interface_ordering import interface_call, owner_spec
from joint_pe import Image
from list_add import COLLECTIONS
from list_add_linked import reference
from migration import require
from ordering_comparers import (GENERIC, GET, SERVICES, TYPES, checked_bindings, check_edge,
                                check_member, check_path, token, type_ref)


TAGS = {name: i for i, (name, _, _) in enumerate(TYPES, 4)}
NAMES = ("Nulls", "Present", "View", "Same", "Shared", *TAGS, "Branch", "Missing", "Recover", "Relay")
CONTROLS = ("UnsupportedBool", "UnsupportedEnum")
COMPARE, HAS, CTOR, ACTIVATE = 0xA30A, 0x1AD2, 0x1AD1, 0xA307


def bindings(core):
    approved = checked_bindings(core)
    for caller, offset, declared, selected in (
            (0xA2BC, 0x4B, 0xAA6, 0x88A), (0xA2BC, 0x62, 0xAA8, 0x88F),
            (0x88A, 1, 0xA9B, 0x888), (0x88F, 6, 0xB0D, 0x8C0), (0x91E, 8, 0xA9C, 0x889)):
        source, site, operand = token(caller), f"IL_{offset:04X}", token(declared)
        raw = core.site(source, site, operand)[0]
        base, target = core.method(operand), core.method(token(selected))
        require(raw.startswith("6f") and base.owner == "System.Type" and base.flags & 0x40 and
                target.owner == "System.RuntimeType" and target.flags & 0x140 == 0x40 and
                base.name == target.name and base.signature == target.signature and target.ordinary_il(),
                "invalid nullable type-query override")
        approved["virtual_calls"].add((CORE, source, site, operand, CORE, token(selected), target.full_name))
    ctor = core.method(token(ACTIVATE))
    origins = {row[:5] for row in approved["activations"]}
    require(len(origins) == 1 and ctor.full_name == "System.Collections.Generic.NullableComparer`1::.ctor" and
            ctor.flags == 0x1886 and ctor.signature.hex() == "200001" and ctor.ordinary_il(),
            "wrong nullable ordering activation")
    approved["activations"].add((*origins.pop(), token(ACTIVATE), ctor.full_name))
    return approved

def routes():
    for name in NAMES:
        for x in INPUTS:
            if name == "Missing" or (name == "Branch" and x < 0):
                continue
            tag = TAGS.get(name, 9 if name == "Relay" else 8)
            yield name, GET, tag, None
            if name == "Same":
                yield name, GET, 8, None
                yield name, GET, None, None
                yield name, GET, 10, None
            if name == "Recover":
                yield name, COMPARE, 8, (x >= 0, True)
                yield name, GET, 8, None
                continue
            if name == "Nulls":
                pairs = ((False, True), (True, False), (False, False))
            elif name == "View":
                pairs = ((x >= 0, x != 0),)
            elif name in TAGS:
                pairs = ((True, True),) * 3 + ((False, True),)
            else:
                pairs = ((True, True),)
            for pair in pairs:
                yield name, COMPARE, tag, pair
            if name == "Shared":
                yield name, GET, None, None
                yield name, GENERIC, None, None


def check_closed(client, frame, entry, tag, rid):
    _, _, caller, site, operand, *_ = frame.row
    spec = owner_spec(client, operand)
    raw, slot = client.site(caller, site, operand)
    require(len(spec) == 9 and spec[:2].hex() == "1512" and spec[2] & 3 == 1 and
            spec[3:6].hex() == "011511" and spec[6] & 3 == 1 and
            type_ref(client, spec[6] >> 2) == "Nullable`1" and spec[7:] == bytes((1, tag)),
            "wrong nullable ordering type")
    if entry in ("View", "Branch", "Recover") and rid == COMPARE:
        interface_call(client, caller, site, operand, spec[4:])
        return
    require(type_ref(client, spec[2] >> 2, "System.Collections") == "Comparer`1", "wrong owner")
    if rid == GET:
        signature = bytes((0, 0, 0x15, 0x12, spec[2], 1, 0x13, 0))
        require(raw.startswith("28") and slot == ("get_Default", signature.hex(), ""), "wrong default getter")
    else:
        require(raw.startswith("6f") and slot == ("Compare", "20020813001300", ""), "wrong nullable slot")


def check_activation(core, frame, tag, initialized):
    if tag in initialized:
        require(not frame.children, "nullable initializer ran twice")
        return
    initialized.add(tag)
    services, calls = Counter(), []
    for event in list(frame.events())[1:-1]:
        if event.event == "return":
            continue
        check_edge(core, event)
        target = int(event.row[6][2:], 16)
        if event.event == "enter":
            calls.append(target)
        else:
            require(event.event == "service", "unexpected activation fault")
            services[target] += 1
    path = [0xA2B5, 0xA2BC, 0x890, 0x8DE, 0x88A, 0x6ED, 0x912, 0x91E, 0x88F, 0x754,
            0x712, ACTIVATE, 0xA2B4, 0x6ED]
    reflection = Counter({0x835F: 7, 0x8178: 1, 0x8362: 1, 0x752: 1, 0x73B: 1,
                          0x3DFE: 1, 0x724: 1, 0x80F: 1, 0x7AAC: 1, 0x761: 1})
    require(len(calls) == 186 and [method for method in calls if method in path] == path and
            services == SERVICES + reflection, "incorrect nullable initialization graph")


def check_compare(core, frame, tag, pair, initialized):
    expected = [(2, HAS), (11 if pair[0] else 45, HAS)]
    if all(pair):
        expected += [(18, GET), (35, GENERIC)]
    for child, (offset, rid) in zip(frame.children, expected, strict=True):
        _, source, caller, site, operand, target, method, label = child.row
        body = core.method(method)
        require(source == target == CORE and caller == token(COMPARE) and method == token(rid) and
                site == f"IL_{offset:04X}" and body.ordinary_il() and body.full_name == label and
                child.outcome == "return" and operand.startswith("0A"), "wrong nullable child")
        raw, slot = core.site(caller, site, operand)
        require(raw.startswith("6f" if rid == GENERIC else "28") and
                slot == (body.name, body.signature.hex(), ""), "wrong nested comparer reference")
        if rid == HAS:
            require(not child.children and body.owner == "System.Nullable`1" and
                    body.code.hex() == "027bad07000a2a", "wrong HasValue path")
        else:
            check_path(core, child, TYPES[tag - 4][0], rid, initialized)

def verify_paths(core, client, caller_hash, traces, frames):
    initialized, payloads, dispatch = set(), set(), []
    linked = []
    for frame in frames:
        outer, source, caller, site, operand, target, method, label = frame.row
        body = core.method(method)
        require(source == caller_hash and target == CORE and body.ordinary_il() and body.full_name == label and
                frame.outcome == "return", "invalid root")
        if method in (token(CTOR), token(HAS)):
            raw, slot = client.site(caller, site, operand)
            spec = owner_spec(client, operand)
            require(not frame.children and slot == (body.name, body.signature.hex(), "") and
                    raw[:2] in ("28", "73") and spec[:2].hex() == "1511" and
                    type_ref(client, spec[2] >> 2) == "Nullable`1" and spec[3:] in (bytes((1, 8)), bytes((1, 10))),
                    "wrong existing nullable helper")
            continue
        linked.append(frame)
        dispatch.append([label, site, "20000", method, outer, caller])

    for frame, (entry, rid, tag, pair) in zip(linked, routes(), strict=True):
        outer, _, caller, _, _, _, method, _ = frame.row
        name = entry
        if rid == COMPARE:
            if entry in ("View", "Branch", "Recover"):
                name = "Compare"
            elif entry == "Relay":
                name = "Unsigned"
        require(outer == "Entry::" + entry and method == token(rid) and
                client.method(caller).full_name == "Entry::" + name, "wrong dispatch " + str(frame.row))
        if not tag:
            check_member(client, frame, "I4", rid, core.method(method))
            check_path(core, frame, "I4", rid, payloads)
        else:
            check_closed(client, frame, entry, tag, rid)
            if rid == GET:
                check_activation(core, frame, tag, initialized)
            else:
                check_compare(core, frame, tag, pair, payloads)
    require(initialized == set(TAGS.values()) and payloads == set(TAGS), "missing closed fields")
    require(dispatch == [row for row in traces if row[2] == "20000"] and
            not any(row[2:4] in (["1005F", "00000042"], ["100B8", "0000002A"]) for row in traces),
            "wrong comparer trace")
    shared = [row for row in traces if row[0] == "Entry::Compare" and row[2] == "6F"]
    expected_shared = {"Entry::View": 5, "Entry::Branch": 5, "Entry::Missing": 5, "Entry::Recover": 10}
    require(Counter(row[4] for row in shared) == expected_shared
            and sum(row[0] == "Other::Compare" and row[2] == "10079" for row in traces) == 2,
            "missing real interface dispatch or null check")
    print(f"PASS {len(linked)} comparer calls, {len(initialized)} nullable and {len(payloads)} payload fields")

def reject_invalid(hosts, fx, out, caller, oracle, client, core):
    def reject(label, entry, status, app=caller, images=fx):
        values, traces, frames = capture(hosts, images, out, app, label, (entry,), oracle)
        require(not frames and not traces and all(code == status for _, code in values.values()),
                label + " must fail before execution")

    for label, entry in (("unsupported-bool", "UnsupportedBool"), ("unsupported-enum", "UnsupportedEnum")):
        reject(label, entry, 5)
    for label, images in (("missing-facade", fx[:2]), ("missing-core", [fx[0], fx[2]]),
                          ("missing-runtime", fx[1:]), ("duplicate-runtime", [*fx, fx[0]]),
                          ("duplicate-facade", [*fx, fx[2]]), ("duplicate-core", [*fx, fx[1]])):
        reject(label, "Present", 5, images=images)

    # Only NovaCLR executes mutations. Keep the signatures and stack widths of
    # both valid call sites and change which closed getter supplies the receiver.
    clone = out / "InvalidOrdering.dll"
    original, runtime = caller.read_bytes(), fx[1].read_bytes()

    def patch(data, offset, before, after):
        end = offset + len(before)
        require(data[offset:end] == before and len(before) == len(after) and before != after, "mutation drift")
        clone.write_bytes(data[:offset] + after + data[end:])

    try:
        bodies = {m.name: m.code for i in range(1, client.counts[6] + 1)
                  if (m := client.method(token(i))).owner == "Entry"}
        for entry, other in (("Present", "Relay"), ("U1", "I1"), ("I8", "U8")):
            src, dst = bodies[entry], bodies[other]
            require(src[0] == dst[0] == 0x28 and original.count(src) == 1, "missing closed getter")
            patch(original, original.index(src) + 1, src[1:5], dst[1:5])
            reject("wrong-" + entry, entry, 3, app=clone)

        images = [fx[0], clone, fx[2]]
        start, stride, widths = core.tables[6]
        flags = start + (COMPARE - 1) * stride + sum(widths[:2])
        patch(runtime, flags, bytes.fromhex("c600"), bytes.fromhex("c601"))
        reject("new-slot", "Present", 5, images=images)
        header = core.offset(core.method(token(COMPARE)).rva)
        code = header + (1 if runtime[header] & 3 == 2 else 4 * (core.u16(header) >> 12))
        # ldarg.1 ldfld value must read the payload, even if only HasValue
        # would fit a subsequent evaluation-stack operand.
        patch(runtime, code + 25, bytes.fromhex("ac07000a"), bytes.fromhex("ad07000a"))
        reject("wrong-field", "Present", 5, images=images)
        start, stride, widths = core.tables[42]
        row, = [rid for rid in range(1, core.counts[42] + 1) if core.row(42, rid)[2] == 0xAAC * 2]
        patch(runtime, start + (row - 1) * stride + widths[0], bytes((24, 0)), bytes((8, 0)))
        reject("bad-constraint", "Nulls", 5, images=images)
    finally:
        clone.unlink(missing_ok=True)


def verify(hosts, runtime, out, source):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in images]
    require(all(digest(path) == images[path.name] for path in fx), "unexpected framework")
    caller, oracle = reference(out, "NullableOrdering", source.read_text(encoding="utf-8"), (*NAMES, *CONTROLS))
    caller_hash = digest(caller)
    with closing(Image(caller, caller_hash)) as client, closing(Image(fx[1], CORE)) as core:
        for label, libs in (("registered", fx), ("reverse", fx[::-1])):
            values, traces, frames = capture(hosts, libs, out, caller, label, NAMES, oracle, **bindings(core))
            require(all(values[n, x] == (v, 0) for n in NAMES for x, v in zip(INPUTS, oracle[n])),
                    "nullable ordering result or exception mismatch")
            verify_paths(core, client, caller_hash, traces, frames)
        reject_invalid(hosts, fx, out, caller, oracle, client, core)
        print("PASS nullable integral comparer initialization, dispatch, boundaries and refusals")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("--hosts", "--runtime", "--out"):
        parser.add_argument(option, required=True, type=Path)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("NullableOrdering.cs"))
    options = parser.parse_args()
    verify(options.hosts, options.runtime, options.out, options.source)
