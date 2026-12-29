"""Exercise ordinary and interface Int32 comparison with pinned .NET 10.0.14.

python -B tests/compat/bcl_audit/int32_ordering.py --hosts HOSTS --runtime FX --out NEW
Use --source FILE when the C# fixture is stored separately.
"""
import argparse
from collections import Counter
from contextlib import closing
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from interface_ordering import interface_call
from joint_pe import Image
from list_add import COLLECTIONS
from list_add_linked import reference
from migration import require
from ordering_comparers import ENUM, GENERIC, GET, checked_bindings, check_member, check_path, token


NAMES = ("FromCollection", "Direct", "View", "Branch", "Missing", "Distinct",
         "Reuse", "Unsigned", "Enum", "Custom")
NATIVE_GET = ("1005F", "00000042")
NATIVE_COMPARE = ("100B8", "0000002A")
LOCAL = "Reverse::System.Collections.Generic.IComparer<System.Int32>.Compare"


def routes():
    for entry in NAMES:
        for x in INPUTS:
            if entry == "FromCollection":
                # An existing sorted collection supplies the receiver before
                # the first explicit default getter in this execution context.
                yield entry, entry, "I4", GENERIC
            elif entry == "Direct":
                for _ in range(3):
                    yield entry, entry, "I4", GET
                    yield entry, entry, "I4", GENERIC
            elif entry in ("View", "Reuse"):
                yield entry, entry, "I4", GET
                yield entry, entry, "I4", GENERIC
                if entry == "Reuse":
                    yield entry, entry, "I4", GENERIC
            elif entry == "Missing" or (entry == "Branch" and x >= 0):
                yield entry, entry, "I4", GET
                yield entry, "Compare", "I4", GENERIC
            elif entry == "Distinct":
                for name in ("I4", "I4", "U4", "Plain"):
                    yield entry, entry, name, GET
                yield entry, entry, "I4", GENERIC
            elif entry in ("Unsigned", "Enum"):
                name = "U4" if entry == "Unsigned" else "Plain"
                yield entry, entry, name, GET
                yield entry, entry, name, GENERIC if name == "U4" else ENUM


def verify_paths(frames, traces, client, caller_hash, core):
    initialized, dispatch = set(), []
    calls = services = compared = 0
    for frame, (entry, method, name, root) in zip(frames, routes(), strict=True):
        outer, source, caller, site, operand, library, target, label = frame.row
        body = core.method(target)
        require(outer == "Entry::" + entry and client.method(caller).full_name == "Entry::" + method and
                source == caller_hash and library == CORE and target == token(root) and
                label == body.full_name and frame.outcome == "return" and body.ordinary_il(), str(frame.row))
        if name == "I4" and root == GENERIC and entry != "Direct":
            interface_call(client, caller, site, operand, bytes((8,)))
        else:
            check_member(client, frame, name, root, body)
        count, vm = check_path(core, frame, name, root, initialized)
        calls += count
        services += vm
        compared += root == GENERIC and name == "I4"
        dispatch.append([label, site, "20000", target, outer, caller])
    require(initialized == {"I4", "U4", "Plain"} and [t for t in traces if t[2] == "20000"] == dispatch,
            "wrong initialization or managed dispatch")
    counts = Counter(tuple(t[2:4]) for t in traces)
    require(not counts[NATIVE_GET] and not counts[NATIVE_COMPARE], "unexpected native integer comparison")
    local = Counter((t[0], t[2]) for t in traces if t[0].startswith("Reverse::") and "Compare" in t[0])
    require(local == {(LOCAL, op): 7 for op in ("28", "10079", "7B")}, "explicit implementation or GC lost")
    shared = [t for t in traces if t[0] == "Entry::Compare" and t[2] == "6F"]
    require(Counter(t[4] for t in shared) == {"Entry::Branch": 5, "Entry::Missing": 10, "Entry::Custom": 5},
            "wrong shared callvirt counts")
    for _, site, _, operand, _, caller in shared:
        interface_call(client, caller, site, operand, bytes((8,)))
    print(f"PASS {compared} Int32 comparisons, {len(frames)} roots, {calls} managed calls, {services} services")


def verify_refusals(hosts, fx, out, caller, oracle, client, core):
    def reject(label, names, status, app=caller, images=fx):
        results, traces, frames = capture(hosts, images, out, app, label, names, oracle)
        require(not traces and not frames and all(code == status for _, code in results.values()),
                label + " must reject before execution")

    reject("custom-collection", ("UnsupportedCollection",), 3)
    for label, images in (("missing-core", [fx[0], fx[2]]), ("duplicate-facade", [*fx, fx[2]]),
                          ("duplicate-core", [*fx, fx[1]])):
        reject(label, ("Direct", "View"), 5, images=images)
    reject("missing-runtime", ("View",), 5, images=fx[1:])
    reject("duplicate-runtime", ("View",), 5, images=[*fx, fx[0]])

    clone = out / "InvalidOrder.dll"
    original, runtime = caller.read_bytes(), fx[1].read_bytes()

    def patch(data, start, before, after):
        end = start + len(before)
        require(data[start:end] == before and len(before) == len(after) and before != after, "mutation drift")
        clone.write_bytes(data[:start] + after + data[end:])

    try:
        # The verifier must distinguish all three receivers despite identical
        # stack widths. No mutated assembly is run by the .NET oracle.
        bodies = {m.name: m.code for i in range(1, client.counts[6] + 1)
                  if (m := client.method(token(i))).owner == "Entry"}
        for entry, other in (("Direct", "Unsigned"), ("View", "Enum"), ("Unsigned", "Direct")):
            src, dst = bodies[entry], bodies[other]
            require(src[0] == dst[0] == 0x28 and original.count(src) == 1, "missing getter")
            patch(original, original.index(src) + 1, src[1:5], dst[1:5])
            reject("wrong-" + entry, (entry,), 3, app=clone)

        images = [fx[0], clone, fx[2]]
        # A private implementation cannot supply the implicit constrained slot.
        start, stride, widths = core.tables[6]
        flags = start + (0x165A - 1) * stride + sum(widths[:2])
        patch(runtime, flags, bytes.fromhex("e601"), bytes.fromhex("e101"))
        reject("invalid-primitive", ("Direct", "FromCollection"), 5, images=images)
        # Change the generic argument of the original constrained prefix.
        header = core.offset(core.method(token(GENERIC)).rva)
        code = header + (1 if runtime[header] & 3 == 2 else 4 * (core.u16(header) >> 12))
        patch(runtime, code + 21, bytes.fromhex("0400001b"), bytes.fromhex("2b00001b"))
        reject("wrong-type-variable", ("View",), 5, images=images)
    finally:
        clone.unlink(missing_ok=True)


def verify(hosts, runtime, out, source):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in images]
    require(all(digest(path) == images[path.name] for path in fx), "unexpected framework")
    caller, oracle = reference(out, "Int32Ordering", source.read_text(encoding="utf-8"),
                               (*NAMES, "UnsupportedCollection"))
    caller_hash = digest(caller)
    with closing(Image(caller, caller_hash)) as client, closing(Image(fx[1], CORE)) as core:
        approved = checked_bindings(core)
        for label, libs in (("registered", fx), ("reverse", fx[::-1])):
            values, traces, frames = capture(hosts, libs, out, caller, label, NAMES, oracle, **approved)
            require(all(values[n, x] == (v, 0) for n in NAMES for x, v in zip(INPUTS, oracle[n])),
                    "wrong Int32 ordering")
            verify_paths(frames, traces, client, caller_hash, core)
        # The existing priority suite does not register System.Collections.
        # Its historical adapter is a control, excluded from managed counts.
        names = ("Direct", "View", "FromCollection", "Reuse")
        values, traces, frames = capture(hosts, fx[:2], out, caller, "unregistered", names, oracle)
        counts = Counter(tuple(t[2:4]) for t in traces)
        require(not frames and counts[NATIVE_GET] == 25 and counts[NATIVE_COMPARE] == 35 and
                all(values[n, x] == (v, 0) for n in names for x, v in zip(INPUTS, oracle[n])),
                "unregistered adapter changed")
        verify_refusals(hosts, fx, out, caller, oracle, client, core)
        print("PASS Int32 ordering, receiver checks and registration boundaries")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("--hosts", "--runtime", "--out"):
        parser.add_argument(option, required=True, type=Path)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("Int32Ordering.cs"))
    options = parser.parse_args()
    verify(options.hosts, options.runtime, options.out, options.source)
