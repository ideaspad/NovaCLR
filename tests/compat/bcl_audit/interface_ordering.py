"""Validate IComparer<T> dispatch against the pinned .NET 10.0.14 oracle.

python -B tests/compat/bcl_audit/interface_ordering.py --hosts HOSTS --runtime FX --out NEW
Use --source FILE if InterfaceOrdering.cs is stored separately.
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
from ordering_comparers import ENUM, GENERIC, GET, checked_bindings, check_member, check_path, token


DIRECT = {"SignedByte": "I1", "ByteOrder": "U1", "SignedShort": "I2", "HalfWordOrder": "U2",
          "WordOrder": "U4", "WideOrder": "I8", "UnsignedOrder": "U8", "EnumWord": "Word",
          "EnumOther": "Other", "EnumTiny": "Tiny", "EnumLong": "Wide"}
NAMES = (*DIRECT, "Retained", "ThroughMethod", "ThroughLong", "NullReceiver", "Alternate", "Explicit", "LocalOnly")
EXPLICIT = "Stateful::System.Collections.Generic.IComparer<System.Int64>.Compare"


def routes():
    for entry in NAMES:
        for value in INPUTS:
            if entry == "Retained":
                for name in ("Word", "Other", "U4", "Word", "U4"):
                    yield entry, entry, name, GET
                for name in ("Word", "Other", "U4"):
                    yield entry, entry, name, GENERIC if name == "U4" else ENUM
            elif entry in DIRECT:
                name = DIRECT[entry]
                yield entry, entry, name, GET
                yield entry, entry, name, ENUM if entry.startswith("Enum") else GENERIC
            elif entry in ("ThroughLong", "Explicit"):
                yield entry, entry, "I8", GET
                yield entry, "CallLong", "I8", GENERIC
            elif entry != "LocalOnly" and (entry != "Alternate" or value >= 0):
                yield entry, entry, "Word", GET
                yield entry, "CallWord", "Word", ENUM


def owner_spec(client, operand):
    require(operand.startswith("0A"), "expected MemberRef")
    parent = client.row(10, int(operand[2:], 16))[0]
    require(parent & 7 == 4, "expected generic TypeSpec")
    return client.blob(client.row(27, parent >> 3)[0])


def interface_call(client, caller, site, operand, argument):
    raw, slot = client.site(caller, site, operand)
    spec = owner_spec(client, operand)
    require(len(raw) == 10 and raw.startswith("6f") and slot == ("Compare", "20020813001300", "") and
            spec[:2].hex() == "1512" and spec[2] & 3 == 1 and spec[3] == 1 and spec[4:] == argument,
            "wrong closed ordering interface")
    scope, name, ns = client.row(1, spec[2] >> 2)
    require(scope & 3 == 2 and client.string(name) == "IComparer`1" and
            client.string(ns) == "System.Collections.Generic" and
            client.string(client.row(35, scope >> 2)[6]) == "System.Runtime", "wrong ordering interface identity")


def verify_paths(frames, traces, client, caller_hash, core):
    initialized, arguments, linked = set(), {}, []
    managed = services = 0
    for frame, (entry, method, name, root) in zip(frames, routes(), strict=True):
        outer, source, caller, site, operand, library, target, label = frame.row
        body = core.method(target)
        require(outer == "Entry::" + entry and client.method(caller).full_name == "Entry::" + method and
                source == caller_hash and library == CORE and target == token(root) and
                label == body.full_name and frame.outcome == "return" and body.ordinary_il(), str(frame.row))
        if root == GET:
            check_member(client, frame, name, root, body)
            arguments[name] = owner_spec(client, operand)[4:]
        else:
            interface_call(client, caller, site, operand, arguments[name])
        count, vm = check_path(core, frame, name, root, initialized)
        managed += count
        services += vm
        linked.append([label, site, "20000", target, outer, caller])
    require(initialized == set(DIRECT.values()) and [r for r in traces if r[2] == "20000"] == linked,
            "wrong default singleton or linked dispatch")

    # CallWord and CallLong have one callvirt each. Null, local and default
    # receivers must reach that very same instruction with different results.
    sites, controls = Counter(), Counter()
    for method, site, op, operand, outer, caller in traces:
        if op == "20000":
            continue
        require(method == client.method(caller).full_name, "wrong dispatch caller")
        if op == "6F":
            sites[outer] += 1
            if method in ("Entry::CallWord", "Entry::CallLong"):
                interface_call(client, caller, site, operand, arguments["Word" if method.endswith("Word") else "I8"])
        elif op in ("10001", "10079", "7B", "7D"):
            controls[method, op] += 1
        else:
            require(op in ("28", "73"), "unexpected handler " + op)
    expected = {"Entry::" + name: 5 for name in NAMES}
    expected.update({"Entry::Retained": 15, "Entry::NullReceiver": 10, "Entry::Explicit": 15})
    require(sites == expected and controls == {
        ("Entry::Retained", "10079"): 5, ("Entry::Forward", "10079"): 10, ("Entry::Alternate", "10079"): 5,
        ("Entry::Explicit", "10079"): 5, ("ReverseOrder::.ctor", "10001"): 7,
        ("ReverseOrder::Compare", "10079"): 7, ("Stateful::.ctor", "10001"): 10,
        ("Stateful::.ctor", "7D"): 10, (EXPLICIT, "10079"): 10, (EXPLICIT, "7B"): 10,
    }, "local calls, GC roots or implicit/explicit dispatch lost")
    print(f"PASS {sum(sites.values())} callvirt executions, {len(frames)} roots, {managed} IL calls, {services} services")


def reject_invalid(hosts, fx, out, caller, oracle, client, core):
    clone = out / "invalid-interface.dll"
    original, library = caller.read_bytes(), fx[1].read_bytes()

    def reject(label, entry, status, data, offset, before, after):
        end = offset + len(before)
        require(data[offset:end] == before and len(before) == len(after) and before != after, "bad mutation site")
        clone.write_bytes(data[:offset] + after + data[end:])
        images = [fx[0], clone, fx[2]] if data is library else fx
        app = caller if data is library else clone
        results, traces, frames = capture(hosts, images, out, app, label, (entry,), oracle)
        require(not traces and not frames and all(code == status for _, code in results.values()),
                label + " must reject before execution")

    def cell(label, entry, status, image, table, rid, column, replacement):
        start, stride, widths = image.tables[table]
        offset = start + (rid - 1) * stride + sum(widths[:column])
        before = image.row(table, rid)[column].to_bytes(widths[column], "little")
        after = replacement.to_bytes(widths[column], "little")
        reject(label, entry, status, library if image is core else original, offset, before, after)

    try:
        bodies = {m.name: m.code for i in range(1, client.counts[6] + 1)
                  if (m := client.method(token(i))).owner == "Entry"}
        for label, use, other in (("same-storage", "EnumWord", "EnumOther"), ("wrong-sign", "SignedShort", "HalfWordOrder"),
                                  ("wrong-width", "WideOrder", "WordOrder"), ("enum-integer", "WordOrder", "EnumWord"),
                                  ("argument", "ThroughMethod", "EnumOther")):
            code, replacement = bodies[use], bodies[other]
            require(code[0] == replacement[0] == 0x28 and original.count(code) == 1, "wrong getter")
            reject(label, use, 3, original, original.index(code) + 1, code[1:5], replacement[1:5])

        def member(name, start):
            return int.from_bytes(bodies[name][start:start + 4], "little") & 0xFFFFFF

        # Never narrow an interface helper parameter back to Comparer<T>.
        get = client.row(10, member("EnumWord", 1))[0]
        cell("downcast", "ThroughMethod", 3, client, 10, member("EnumWord", -5), 0, get)
        other = client.row(10, member("EnumOther", -5))[0]
        require(client.type_name(client.row(9, 1)[0]) == "ReverseOrder", "missing local interface")
        cell("wrong-local", "LocalOnly", 3, client, 9, 1, 1, (other >> 3) * 4 + 2)
        public = next(i for i in range(1, client.counts[6] + 1)
                      if client.method(token(i)).full_name == "Stateful::Compare")
        cell("wrong-body", "Explicit", 5, client, 25, 1, 1, public * 2)
        require(core.row(9, 2069)[0] == 0xA9D and core.method(token(0xA402)).flags == 0x5C6,
                "unexpected CoreLib slot")
        cell("duplicate", "EnumTiny", 3, core, 9, 2069, 1, core.row(9, 2068)[1])
        cell("interface-map", "EnumTiny", 5, core, 9, 2069, 1, core.row(9, 2072)[1])
        cell("interface-slot", "ByteOrder", 5, core, 6, 0xA402, 2, 0x5C1)
    finally:
        clone.unlink(missing_ok=True)


def audit(hosts, fx, out, caller, oracle):
    caller_hash = digest(caller)
    with closing(Image(caller, caller_hash)) as client, closing(Image(fx[1], CORE)) as core:
        approved = checked_bindings(core)
        values, traces, frames = capture(hosts, fx, out, caller, "interface", NAMES, oracle, **approved)
        require(all(values[n, x] == (v, 0) for n in NAMES for x, v in zip(INPUTS, oracle[n])),
                "unexpected ordering result")
        verify_paths(frames, traces, client, caller_hash, core)
        reject_invalid(hosts, fx, out, caller, oracle, client, core)
        print("PASS closed interface calls, local dispatch and rejection cases")


def verify(hosts, runtime, out, source):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in reversed(images)]
    require(all(digest(path) == images[path.name] for path in fx), "unexpected framework")
    caller, oracle = reference(out, "InterfaceOrdering", source.read_text(encoding="utf-8"), NAMES)
    audit(hosts, fx, out, caller, oracle)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("--hosts", "--runtime", "--out"):
        parser.add_argument(option, required=True, type=Path)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("InterfaceOrdering.cs"))
    options = parser.parse_args()
    verify(options.hosts, options.runtime, options.out, options.source)
