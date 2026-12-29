"""Check Comparer<int>.Create and actual Comparison<int> listener dispatch.

python -B tests/compat/bcl_audit/create_ordering.py --hosts HOSTS --runtime FX --out NEW
Use --source FILE if CreateOrdering.cs is installed separately.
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
from ordering_comparers import GENERIC, GET, checked_bindings, check_member, check_path, token, type_ref


NAMES = ("Direct", "View", "Instance", "Closure", "Lambda", "Branch", "Distinct",
         "Error", "Missing", "Multicast", "Reenter", "Default")
CONTROLS = ("UnsupportedCollection", "OtherDelegate", "Unsigned")
CREATE, COMPARE, INVOKE = 0xA2B1, 0xA302, 0xBD5
GUARD, THROW, NULL = 0xC99, 0xC9D, 0xC95
CTOR, BASE, OBJECT = 0xA301, 0xA2B4, 0x6ED


def factory_member(client, caller, site, operand):
    raw, (name, signature, closed) = client.site(caller, site, operand)
    spec = owner_spec(client, operand)
    sig = bytes.fromhex(signature)
    require(len(raw) == 10 and raw.startswith("28") and name == "Create" and not closed and
            spec[:2].hex() == "1512" and spec[2] & 3 == 1 and spec[3:] == bytes((1, 8)) and
            type_ref(client, spec[2] >> 2, "System.Collections") == "Comparer`1" and
            sig[:10] == bytes((0, 1, 0x15, 0x12, spec[2], 1, 0x13, 0, 0x15, 0x12)) and
            sig[10] & 3 == 1 and type_ref(client, sig[10] >> 2) == "Comparison`1" and
            sig[11:] == bytes((1, 0x13, 0)), "wrong comparison factory signature")


def events(core, client, caller_hash, frame, entry, create):
    path = []
    callbacks = []
    for event in list(frame.events())[1:-1]:
        outer, source, caller, site, operand, library, target, label = event.row
        require(outer == "Entry::" + entry and source == CORE, "wrong nested source")
        if event.event == "throw":
            require(caller == target == token(THROW) and operand == "00000000" and
                    library == CORE and label == core.method(caller).full_name and
                    core.method(caller).code[int(site[3:], 16)] == 0x7A, "wrong null exception site")
        elif event.event.startswith("callback"):
            method = client.method(target)
            require(not create and caller == token(COMPARE) and library == caller_hash and
                    method.full_name == label and method.ordinary_il() and
                    core.site(caller, site, operand)[1][0] == "Invoke", "wrong listener")
            callbacks.append((event.event, method.name))
            continue
        else:
            method = core.method(target)
            raw, slot = core.site(caller, site, operand)
            require(library == CORE and method.full_name == label and slot == (
                    method.name, method.signature.hex(), "") and
                    (target == token(INVOKE) or method.ordinary_il()), "wrong comparison graph edge")
            if target == token(INVOKE):
                require(raw.startswith("6f") and method.owner == "System.Comparison`1" and
                        not method.code and method.impl == 3 and method.flags == 0x1C6,
                        "wrong runtime delegate slot")
        path.append((event.event, int(target[2:], 16)))

    if create:
        expected = [("enter", GUARD)]
        if entry == "Missing":
            expected += [("enter", THROW), ("service", NULL), ("throw", THROW),
                         ("unwind", THROW), ("unwind", GUARD)]
        else:
            expected += [("return", GUARD), ("enter", CTOR), ("enter", BASE), ("enter", OBJECT),
                         ("return", OBJECT), ("return", BASE), ("return", CTOR)]
        require(path == expected and not callbacks, "wrong Create or constructor path")
        return

    require(path == [("service", INVOKE)], "wrong ComparisonComparer override")
    listeners = {"Lambda": ["<Lambda>b__2_0"], "Closure": ["<Closure>b__0"],
                 "Instance": ["Compare"], "Multicast": ["Compare", "Reverse"],
                 "Reenter": ["Nested"], "Error": ["Raise"]}.get(entry, ["Reverse"])
    outcome = "callback-unwind" if entry == "Error" else "callback-return"
    require(callbacks == [(event, name) for name in listeners for event in ("callback", outcome)],
            "wrong callback sequence " + str(callbacks))

def verify_paths(core, client, caller_hash, traces, frames):
    initialized, counts, dispatch = set(), Counter(), []
    for frame in frames:
        outer, source, caller, site, operand, library, target, label = frame.row
        entry = outer.split("::")[1]
        rid = int(target[2:], 16)
        required = "Nested" if entry == "Reenter" and rid in (GET, GENERIC) else entry
        body = core.method(target)
        require(entry in NAMES and client.method(caller).full_name == "Entry::" + required and
                source == caller_hash and library == CORE and body.ordinary_il() and body.full_name == label,
                str(frame.row))
        counts[entry, rid] += 1
        if rid == 0x989:
            require(entry == "Missing" and label == "System.String::op_Equality" and
                    client.site(caller, site, operand)[1][0] == "op_Equality", "parameter name check missing")
        elif rid in (GET, GENERIC):
            check_member(client, frame, "I4", rid, body)
            check_path(core, frame, "I4", rid, initialized)
        else:
            require(rid in (CREATE, COMPARE), "unexpected comparison target " + label)
            if rid == CREATE:
                factory_member(client, caller, site, operand)
            elif entry in ("Closure", "View"):
                interface_call(client, caller, site, operand, bytes((8,)))
            else:
                check_member(client, frame, "I4", rid, body)
            events(core, client, caller_hash, frame, entry, rid == CREATE)
        failed = (entry, rid) in (("Error", COMPARE), ("Missing", CREATE))
        require(frame.outcome == ("unwind" if failed else "return"), "wrong comparison exit")
        if not failed:
            dispatch.append([label, site, "20000", target, outer, caller])

    expected = Counter({("Missing", 0x989): 5})
    for name in NAMES:
        if name != "Default":
            expected[name, CREATE] = 10 if name == "Distinct" else 3 if name == "Branch" else 5
            if name != "Missing":
                expected[name, COMPARE] = 3 if name == "Branch" else 5
        if name in ("Branch", "Distinct", "Default", "Reenter"):
            expected[name, GET] = 2 if name == "Branch" else 5
            if name != "Distinct":
                expected[name, GENERIC] = expected[name, GET]
    require(counts == expected and initialized == {"I4"}, "wrong receiver counts " + str(counts))
    require([t for t in traces if t[2] == "20000"] == dispatch and
            not any(t[2:4] in (["1005F", "00000042"], ["100B8", "0000002A"]) for t in traces),
            "unexpected comparer dispatch")
    print(f"PASS {sum(counts.values())} linked frames and exact callback order")

def reject_invalid(hosts, fx, out, caller, oracle, client, core):
    def reject(label, names, status, app=caller, images=fx):
        values, traces, frames = capture(hosts, images, out, app, label, names, oracle)
        require(not frames and not traces and all(code == status for _, code in values.values()),
                label + " must fail before execution")

    reject("default-only-collection", ("UnsupportedCollection",), 3)
    for label, images in (("missing-facade", fx[:2]), ("missing-core", [fx[0], fx[2]]),
                          ("missing-runtime", fx[1:]), ("duplicate-runtime", [*fx, fx[0]]),
                          ("duplicate-facade", [*fx, fx[2]]), ("duplicate-core", [*fx, fx[1]])):
        reject(label, ("Direct", "View"), 5, images=images)

    # Only NovaCLR sees modified copies. Preserve method size and stack height
    # so the negative tests distinguish closed receiver and delegate identity.
    clone = out / "InvalidComparison.dll"
    original, runtime = caller.read_bytes(), fx[1].read_bytes()

    def patch(data, offset, before, after):
        end = offset + len(before)
        require(data[offset:end] == before and len(before) == len(after) and before != after, "mutation drift")
        clone.write_bytes(data[:offset] + after + data[end:])

    try:
        bodies = {m.name: m.code for i in range(1, client.counts[6] + 1)
                  if (m := client.method(token(i))).owner == "Entry"}
        direct, other, unsigned = (bodies[n] for n in ("Direct", "OtherDelegate", "Unsigned"))
        require(original.count(direct) == 1 and direct[7] == other[7] == 0x73 and
                direct[-6] == unsigned[-6] == 0x6F, "unexpected caller IL")
        start = original.index(direct)
        patch(original, start + 8, direct[8:12], other[8:12])
        reject("wrong-delegate", ("Direct",), 3, app=clone)
        patch(original, start + len(direct) - 5, direct[-5:-1], unsigned[-5:-1])
        reject("wrong-receiver", ("Direct",), 3, app=clone)

        images = [fx[0], clone, fx[2]]
        start, stride, widths = core.tables[6]
        flags = start + (COMPARE - 1) * stride + sum(widths[:2])
        patch(runtime, flags, bytes.fromhex("c600"), bytes.fromhex("c601"))
        reject("new-slot", ("Direct",), 5, images=images)
        start, stride, _ = core.tables[4]
        field = core.row(2, 0xAAA)[4]
        require(core.string(core.row(4, field)[1]) == "_comparison", "missing comparison field")
        patch(runtime, start + (field - 1) * stride, bytes((0x21, 0)), bytes((1, 0)))
        reject("mutable-field", ("Direct",), 5, images=images)
    finally:
        clone.unlink(missing_ok=True)


def verify(hosts, runtime, out, source):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in images]
    require(all(digest(path) == images[path.name] for path in fx), "unexpected framework")
    caller, oracle = reference(out, "CreateOrdering", source.read_text(encoding="utf-8"), (*NAMES, *CONTROLS))
    caller_hash = digest(caller)
    with closing(Image(caller, caller_hash)) as client, closing(Image(fx[1], CORE)) as core:
        for label, libs in (("registered", fx), ("reverse", fx[::-1])):
            values, traces, frames = capture(hosts, libs, out, caller, label, NAMES, oracle, **checked_bindings(core))
            require(all(values[n, x] == (v, 0) for n in NAMES for x, v in zip(INPUTS, oracle[n])),
                    "comparison result or exception mismatch")
            verify_paths(core, client, caller_hash, traces, frames)
        reject_invalid(hosts, fx, out, caller, oracle, client, core)
        print("PASS Comparison<int> factories, GC, reentry, multicast, exceptions and refusal checks")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("--hosts", "--runtime", "--out"):
        parser.add_argument(option, required=True, type=Path)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("CreateOrdering.cs"))
    options = parser.parse_args()
    verify(options.hosts, options.runtime, options.out, options.source)
