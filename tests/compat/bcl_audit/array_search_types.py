"""Replay and audit integer Array.IndexOf<T> and LastIndexOf<T> on both hosts."""
import argparse
from collections import Counter
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from joint_pe import Image
from list_add import COLLECTIONS
from list_add_linked import reference, run
from list_predicate_linked import SCALAR as BACKWARD
from list_search_linked import SCALAR as FORWARD
from migration import require


TYPES = {"Flags": 2, "Signed8": 4, "Bytes": 5, "Text": 3, "Signed16": 6, "Unsigned16": 7,
         "Signed32": 8, "Unsigned32": 9, "Signed64": 10, "Unsigned64": 11}
NAMES = (*TYPES, "Mixed", "Late", "Empty", "NullArray", "Start", "Count")
# Uppercase means IndexOf, lowercase LastIndexOf. Single letter per overload.
TOKENS = dict(zip("ABCabc", ("060002CD", "060002CE", "060002CF", "060002D3", "060002D4", "060002D5")))
FAULTS = {"NullArray": ("06002473", "IL_000B"), "Start": ("06002459", "IL_0007"),
          "Count": ("0600245A", "IL_0008")}
# CoreLib .NET 10.0.14. Each row records the width-specific MethodImpl,
# Unsafe.As/Add/BitCast operands and the two SpanHelpers specializations.
LANES = {
    1: ("06000DBF", "Byte", "055", "038", "056", "057", "06A"),
    2: ("06001609", "Int16", "058", "059", "05A", "05B", "06B"),
    4: ("0600169B", "Int32", "05C", "037", "05D", "05E", "06C"),
    8: ("0600172D", "Int64", "05F", "060", "061", "062", "06D"),
}
PREFIX = {
    1: ("0035 003A 0040 0046 004C", "0059 005E 0064 006A 0070"),
    2: ("0067 006C 0072 0078 007E", "0091 0096 009C 00A2 00A8"),
    4: ("0099 009E 00A4 00AA 00B0", "00CA 00CF 00D6 00DC 00E2"),
    8: ("00CB 00D0 00D6 00DC 00E2", "0108 010D 0114 011A 0120"),
}


def steps(name, x):
    # Counts follow the fixture positions. None is a failing guard.
    if name in TYPES:
        return [(TYPES[name], code, count) for code, count in zip("AaBbCc", (3, 3, 8, 8, 7, 7))]
    if name == "Mixed":
        short = x & 65535
        return [(5, "a", 1), (6, "A", 1 if short == 65535 else 3 if short == 1 else 4),
                (10, "A", 3), (3, "a", 1), (10, "a", 2)]
    if name == "Late":
        return [(11, "A", 31), (11, "a", 31), (11, "A", 30), (11, "a", 30)]
    if name == "Empty":
        return [(5, "a", 0), (3, "A", 0), (10, "C", 0), (10, "c", 0)]
    return {"NullArray": [(6, "C", None)], "Start": [(10, "c", None), (10, "A", 1)],
            "Count": [(7, "C", None), (7, "a", 2)]}[name]


def path(events, code, tag, count, empty_array):
    back = code.islower()
    width = 1 if tag in (2, 4, 5) else 2 if tag in (3, 6, 7) else 4 if tag in (8, 9) else 8
    eq, kind, cast, add, bit, fwd, rev = LANES[width]
    edges = [(*e.row[2:5], e.row[6], e.event) for e in events if e.event in ("enter", "service")]
    if code in "ABab":
        pc = {"A": "000F", "B": "0011", "a": "0013", "b": "0016"}[code]
        require(edges.pop(0) == (TOKENS[code], "IL_" + pc, "2B000069" if back else "2B000053",
                                 TOKENS["c" if back else "C"], "enter"), "wrong array overload")
    if empty_array and code == "a":
        require(not edges, "nonempty path on empty backward search")
        return
    prefix = list(BACKWARD if back else FORWARD)
    pcs = PREFIX[width][int(back)].split()
    for i, (pc, spec) in enumerate(zip(pcs, ("030", cast, add, bit, rev if back else fwd), strict=True), 1):
        src, _, _, dst, event = prefix[i]
        prefix[i] = (src, "IL_" + pc, "2B000" + spec, dst, event)
    require(edges[:len(prefix)] == prefix, f"wrong closed path {code} {tag}")
    tail = edges[len(prefix):]
    require(len(tail) == 3 * count, f"wrong comparison count {code} {tag}")
    owner = "06001EEB" if back else "06001ED9"
    for i in range(0, len(tail), 3):
        a, b, c = tail[i:i + 3]
        require(a[0] == b[0] == c[0] == owner and a[2:] == ("2B000509", "06008366", "service") and
                b[2:] == ("0A000135", eq, "enter") and c[2:] == ("0A000986", "06001F16", "enter"),
                "wrong constrained comparison")
    name = f"System.{kind}"
    target = f"{name}::System.Numerics.IEqualityOperators<{name},{name},System.Boolean>.op_Equality"
    require(all(e.row[7] == target for e in events if e.row[6] == eq), "wrong equality owner")


def audit(image, caller, trace, frames):
    require(not any(r[2] in ("10044", "10045") for r in trace), "native search")
    expected = ((n, step) for n in NAMES for x in INPUTS for step in steps(n, x))
    selected = [f for f in frames if f.row[6] in TOKENS.values()]
    calls, exits, sites = [], [], {}
    comparisons = 0
    for f, (name, (tag, code, count)) in zip(selected, expected, strict=True):
        root, source, method, pc, operand, target, token, full = f.row
        method_name = "LastIndexOf" if code.islower() else "IndexOf"
        require(root == "Entry::" + name and source == caller and target == CORE and token == TOKENS[code] and
                full == "System.Array::" + method_name and operand.startswith("2B"), "wrong array root " + name)
        raw, ref = image.site(method, pc, operand)
        n = "ABC".index(code.upper())
        sig = f"10010{n + 2}081d1e001e00" + "08" * n
        require(raw.startswith("28") and ref == (method_name, sig, f"0a01{tag:02x}"), "wrong caller MethodSpec")
        require(sites.setdefault((tag, code), operand) == operand, "inconsistent shared operand")
        fault = FAULTS[name] if count is None else None
        require(f.outcome == ("unwind" if fault else "return"), "unexpected outcome " + name)
        calls.append((root, pc, "28", operand, root, method))
        exits.append((full, pc, "20001" if fault else "20000", token, root, method))
        inner = list(f.events())[1:-1]
        require(all(e.row[:2] == (root, CORE) and e.row[5] == CORE for e in inner), "foreign search edge")
        require([e.row[2:4] for e in inner if e.event == "throw"] == ([fault] if fault else []),
                "wrong exception origin")
        if fault:
            require(inner[0].row[6] == fault[0] and not any(e.row[6] in ("06008110", "06007BA9") for e in inner),
                    "search continued after failed guard")
        else:
            path(inner, code, tag, count, name == "Empty")
            comparisons += count
    starts = set(calls)
    require(len(set(sites.values())) == 60 and [tuple(r) for r in trace if tuple(r) in starts] == calls and
            [tuple(r) for r in trace if r[2] in ("20000", "20001") and r[3] in TOKENS.values()] == exits,
            "unpaired array call")
    require(comparisons == 2473 and sum(r[2] == "10079" for r in trace) == 5, "comparison or GC coverage")
    return sites


def mutate(image, operand, old, new, out, caller):
    data = bytearray(image.data)
    offset = image.streams["#Blob"][0] + image.row(43, int(operand[2:], 16))[1]
    require(data[offset:offset + 4] == bytes([3, 10, 1, old]), "wrong type blob")
    data[offset + 3] = new
    changed = out / operand / caller.name
    changed.parent.mkdir()
    changed.write_bytes(data)
    return changed


def verify(hosts, runtime, out, source):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    loads = [runtime / n for n in images]
    require(all(digest(p) == images[p.name] for p in loads), "unexpected framework")
    caller, rows = reference(out, "ArraySearchTypes", source.read_text(encoding="utf-8"), NAMES)
    image = Image(caller, digest(caller))
    try:
        for label, fx in (("forward", loads), ("reverse", loads[::-1])):
            trace, frames = run(hosts, fx, out, caller, label, rows)
            sites = audit(image, digest(caller), trace, frames)
        # Double now binds a comparer before the wrong array type is rejected.
        for name, old, new, status in (("Text", 3, 6, 3), ("Signed64", 10, 13, 3), ("Unsigned64", 11, 14, 5)):
            changed = mutate(image, sites[old, "A"], old, new, out, caller)
            actual, trace, frames = capture(hosts, loads, out, changed, "bad" + name, (name,), rows)
            require(not trace and not frames and all(actual[name, x][1] == status for x in INPUTS),
                    "wrong type accepted " + name)
    finally:
        image.close()
    actual, trace, frames = capture(hosts, [], out, caller, "legacy", NAMES, rows)
    require(not frames and all(code == (0 if name == "Signed32" else 5)
                               for (name, _), (_, code) in actual.items()) and
            Counter(r[2] for r in trace) == {"28": 30, "10044": 15, "10045": 15}, "legacy search changed")
    print("PASS per order 80 values, 60 MethodSpecs, 390 calls, 2473 comparisons, 15 caught unwinds")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("ArraySearchTypes.cs.in"))
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.source.resolve())
