"""Trace List<int>.Reverse and Array.Reverse<int> on x64 .NET 10.0.14 and both hosts."""
import argparse
from collections import Counter
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from joint_pe import Image
from list_add import COLLECTIONS
from list_add_linked import reference, run
from list_search_linked import LIST
from migration import require


# Uppercase means call, lowercase means callvirt. The lengths describe the
# requested segments in the caller. Invalid requests never reach a swap.
CASES = {
    "Whole": ("l", [5]), "Window": ("r", [34]), "Mixed": ("lLRr", [4, 2, 2, 2]),
    "Empty": ("l", [0]), "Short": ("rr", [1, 0]), "BadIndex": ("r", [0]),
    "BadCount": ("R", [0]), "BadWindow": ("rr", [0, 2]), "ArrayWhole": ("A", [6]),
    "ArrayWindow": ("SSS", [5, 0, 1]), "ArrayEmpty": ("AA", [0, 1]),
    "ArrayNull": ("S", [0]), "ArrayBadIndex": ("S", [0]), "ArrayBadLength": ("S", [0]),
    "ArrayOverflow": ("S", [0]),
}
ROOTS = {
    "L": ("0600A483", LIST + "Reverse"), "R": ("0600A484", LIST + "Reverse"),
    "A": ("060002D8", "System.Array::Reverse"), "S": ("060002D9", "System.Array::Reverse"),
}
FAULTS = {
    "BadIndex": ("06002455", "IL_0009"), "BadCount": ("06002476", "IL_0007"),
    "BadWindow": ("0600246F", "IL_0006"), "ArrayNull": ("06002473", "IL_000B"),
    "ArrayBadIndex": ("06002455", "IL_0009"), "ArrayBadLength": ("06002457", "IL_0009"),
    "ArrayOverflow": ("0600246F", "IL_0006"),
}


def scalar(code, length):
    edges = []
    if code == "L":
        edges += [("0600A483", "IL_0003", "0A002050", "0600A445", "enter"),
                  ("0600A483", "IL_0008", "0A002065", "0600A484", "enter")]
    if length < 2:
        return edges
    if code in "LR":
        edges.append(("0600A484", "IL_0034", "2B001383", "060002D9", "enter"))
    if code == "A":
        edges += [("060002D8", "IL_0010", "2B000030", "06007BA9", "service"),
                  ("060002D8", "IL_0019", "2B000078", "06001EBA", "enter")]
    else:
        edges += [("060002D9", "IL_0030", "2B000030", "06007BA9", "service"),
                  ("060002D9", "IL_0036", "2B000079", "06008363", "service"),
                  ("060002D9", "IL_003D", "2B000078", "06001EBA", "enter")]
    edges += [
        ("06001EBA", "IL_0000", "2B000092", "06008134", "service"),
        ("06001EBA", "IL_003D", "2B00005C", "06008362", "service"),
        ("06001EBA", "IL_0043", "06001EB8", "06001EB8", "enter"),
        ("06001EB8", "IL_0005", "0600531F", "0600531F", "service"),
        ("06001EB8", "IL_00AE", "06006D20", "06006D20", "service"),
        ("06001EB8", "IL_0141", "06004F37", "06004F37", "service"),
        ("06001EB8", "IL_01CB", "2B0004FE", "06008364", "service"),
        ("06001EB8", "IL_01D1", "2B0004FF", "06001EBB", "enter"),
        ("06001EBB", "IL_0004", "2B000509", "06008366", "service"),
        ("06001EBB", "IL_000A", "2B00050A", "06008385", "service"),
    ]
    return edges + [
        ("06001EBB", "IL_002C", "2B000079", "06008363", "service"),
        ("06001EBB", "IL_0034", "2B00050A", "06008385", "service"),
        ("06001EBB", "IL_003C", "2B00050B", "06008372", "service"),
    ] * (length // 2)


def native(trace):
    return Counter(r[2] for r in trace if r[2] == "10026" or (r[2] == "100B8" and r[3] == "0000001A"))


def audit(image, caller, trace, frames):
    require(not native(trace), "unexpected native reverse")
    expected = [(name, i, s, sizes[i]) for name, (path, sizes) in CASES.items()
                for _ in INPUTS for i, s in enumerate(path)]
    selected = [f for f in frames if f.row[6:] in ROOTS.values()]
    calls, exits = [], []
    shared = {}
    for f, (name, index, step, length) in zip(selected, expected, strict=True):
        root, source, method, pc, operand, target, token, full = f.row
        code = step.upper()
        opcode = "28" if step.isupper() else "6F"
        fault = FAULTS.get(name) if index == 0 else None
        require(root == "Entry::" + name and source == caller and target == CORE and
                (token, full) == ROOTS[code], "wrong reverse binding " + name)
        raw, ref = image.site(method, pc, operand)
        require(raw.startswith(opcode.lower()) and ref[0] == "Reverse" and
                ref[2] == ("0a0108" if code in "AS" else ""), "wrong reverse site")
        require(shared.setdefault(code, operand) == operand, "expected shared reverse operand")
        calls.append((root, pc, opcode, operand, root, method))
        exits.append((full, pc, "20001" if fault else "20000", token, root, method))
        require(f.outcome == ("unwind" if fault else "return"), "wrong reverse outcome")
        nested = list(f.events())[1:-1]
        require(all(e.row[:2] == (root, CORE) and e.row[5] == CORE for e in nested), "foreign reverse edge")
        require([e.row[2:4] for e in nested if e.event == "throw"] == ([fault] if fault else []),
                "wrong reverse throw origin " + name)
        edges = [(*e.row[2:5], e.row[6], e.event) for e in nested if e.event in ("enter", "service")]
        if fault:
            require(edges and edges[0][0] == token and edges[0][3:] == (fault[0], "enter") and
                    not any(edge[3] in ("060002D9", "06001EBA", "06001EBB") for edge in edges),
                    "reverse ran past a failed guard")
        else:
            require(edges == scalar(code, length), "wrong scalar reverse path " + name)
    sites = set(calls)
    require([tuple(r) for r in trace if tuple(r) in sites] == calls and
            [tuple(r) for r in trace if r[2] in ("20000", "20001") and
             (r[3], r[0]) in ROOTS.values()] == exits, "unpaired reverse call")
    cursors = [f for f in frames if f.row[6] == "0600A48F" and f.outcome == "unwind"]
    require(Counter(f.row[0] for f in cursors) == {"Entry::Whole": 5, "Entry::Empty": 5, "Entry::Short": 10} and
            all([e.row[2:4] for e in f.events() if e.event == "throw"] == [("06002495", "IL_000A")]
                for f in cursors), "wrong cursor version")
    require(sum(r[2] == "10079" for r in trace) == 10, "missing collections")
    return shared


def wrong_length(image, operand, signature, out, caller):
    # UInt32 uses the same stack representation. It must not bind as Int32.
    require(image.reference(operand)[1] == signature, "unexpected reverse signature")
    member = int(operand[2:], 16)
    if operand.startswith("2B"):
        member = image.row(43, member)[0] >> 1
    at = image.streams["#Blob"][0] + image.row(10, member)[2]
    data = bytearray(image.data)
    size = len(signature) // 2
    require(data[at] == size and data[at + size] == 8, "unexpected signature blob")
    data[at + size] = 9
    changed = out / operand / caller.name
    changed.parent.mkdir()
    changed.write_bytes(data)
    return changed


def verify(hosts, runtime, out, source):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    loads = [runtime / name for name in images]
    require(all(digest(p) == images[p.name] for p in loads), "unexpected framework")
    caller, rows = reference(out, "ListReverse", source.read_text(encoding="utf-8"), tuple(CASES))
    image = Image(caller, digest(caller))
    try:
        for label, fx in (("forward", loads), ("reverse", loads[::-1])):
            trace, frames = run(hosts, fx, out, caller, label, rows)
            sites = audit(image, digest(caller), trace, frames)
        for name, code, sig in (("Window", "R", "2002010808"), ("ArrayWindow", "S", "100103011d1e000808")):
            changed = wrong_length(image, sites[code], sig, out, caller)
            actual, trace, frames = capture(hosts, loads, out, changed, "bad" + name, (name,), rows)
            require(not trace and not frames and all(actual[name, x][1] == 5 for x in INPUTS),
                    "wrong reverse length type accepted")
    finally:
        image.close()
    legacy = {k: rows[k] for k in CASES if k not in FAULTS}
    trace, frames = run(hosts, [], out, caller, "legacy", legacy)
    require(not frames and native(trace) == {"100B8": 45, "10026": 30}, "unregistered reverse changed")
    print("PASS per order 75 values, 65 list calls, 50 array calls, 45 scalar loops, 150 swaps, 35 unwinds")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("ListReverse.cs.in"))
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.source.resolve())
