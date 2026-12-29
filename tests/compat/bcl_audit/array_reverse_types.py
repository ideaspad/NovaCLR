"""Audit closed Array.Reverse<T> calls against x64 .NET 10.0.14 and both hosts."""
import argparse
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from joint_pe import Image
from list_add import COLLECTIONS
from list_add_linked import reference, run
from list_reverse import native, scalar, wrong_length
from migration import require


# Every step is the actual MethodSpec argument, overload and requested length.
CASES = {
    "Short": [(6, "A", 5), (6, "S", 3)],
    "UnsignedShort": [(7, "S", 4), (7, "A", 6)],
    "Characters": [(3, "A", 5), (3, "S", 2)],
    "Unsigned": [(9, "A", 5), (9, "S", 3)],
    "Single": [(12, "A", 4), (12, "S", 2)],
    "Long": [(10, "A", 5), (10, "S", 3)],
    "UnsignedLong": [(11, "S", 3), (11, "A", 4)],
    "Double": [(13, "A", 5), (13, "S", 3)],
    "Text": [(14, "A", 6), (14, "S", 4)],
    "Mixed": [(8, "A", 3), (9, "A", 3), (10, "A", 3), (14, "A", 3), (10, "S", 2), (8, "S", 2)],
    "Bytes": [(5, "A", 30), (5, "S", 15)],
    "SignedBytes": [(4, "S", 5), (4, "A", 7)],
    "Flags": [(2, "A", 9), (2, "S", 7)],
    "ByteTail": [(5, "S", 18), (5, "S", 20), (5, "S", 3)],
    "NullArray": [(14, "S", None)],
    "Negative": [(10, "S", None)],
    "Overflow": [(7, "S", None), (7, "A", 2)],
    "Degenerate": [(13, "A", 0), (14, "S", 0), (4, "A", 1)],
}
FAULTS = {"NullArray": ("06002473", "IL_000B"), "Negative": ("06002457", "IL_0009"),
          "Overflow": ("0600246F", "IL_0006")}
ROOTS = {"A": ("060002D8", "100101011d1e00"), "S": ("060002D9", "100103011d1e000808")}
# Specialization, Unsafe.As, hardware queries, Unsafe.Add, scalar tail.
LANES = {
    1: ("06001EAA", "0011", "2B000055", "0017", "0171", "0242", "03CF", "2B000028", "03D5", "2B0004E6"),
    2: ("06001EB6", "0027", "2B00010A", "002D", "010E", "01FA", "02AD", "2B0001BF", "02B3", "2B0004F5"),
    4: ("06001EB8", "003D", "2B00005C", "0043", "00AE", "0141", "01CB", "2B0004FE", "01D1", "2B0004FF"),
    8: ("06001EB9", "0053", "2B00005F", "0059", "00A0", "011A", "01A4", "2B000506", "01AA", "2B000507"),
}
# Expected 8-byte pairs, 4-byte pairs and remaining scalar length for each byte fixture.
WORDS = {30: (2, 0, 0), 15: (1, 0, 0), 9: (1, 0, 0), 7: (0, 1, 0), 5: (0, 1, 0),
         18: (1, 0, 2), 20: (1, 1, 0), 3: (0, 0, 3)}


def byte_pair(wide):
    if wide:
        pcs = ("0303", "0308", "0312", "0317", "0320", "0327", "032C", "0334", "033B", "0340")
        load, store, rev = "2B00022C", "2B000222", "06003D9F"
    else:
        pcs = ("036D", "0372", "037C", "0381", "038A", "0391", "0396", "039E", "03A5", "03AA")
        load, store, rev = "2B00022B", "2B000221", "06003D9E"
    edges = []

    def service(pc, operand, target):
        edges.append(("06001EAA", "IL_" + pc, operand, target, "service"))

    def call(method, pc, target):
        edges.append((method, "IL_" + pc, target, target, "enter"))

    for i in (0, 2):
        service(pcs[i], "2B000028", "06008364")
        service(pcs[i + 1], load, "06008379")
    for i in (4, 7):
        service(pcs[i], "2B000028", "06008364")
        call("06001EAA", pcs[i + 1], rev)
        if wide:
            call(rev, "0001", "06003DA6")
        for pc in (("0002", "0010") if wide else ("0001",)):
            call("06003DA6" if wide else rev, pc, "06003DA5")
            call("06003DA5", "0008", "06002D09")
            call("06003DA5", "0015", "06002D06")
        service(pcs[i + 2], store, "0600837B")
    return edges


def path(tag, code, length):
    if length < 2:
        return []
    prefix = [e for e in scalar(code, length) if e[0] == ROOTS[code][0] or e[3] == "06008134"]
    if tag == 14:
        prefix.append(("06001EBA", "IL_0061", "2B000508", "06001EBB", "enter"))
    else:
        width = next(n for n, tags in ((1, (2, 4, 5)), (2, (3, 6, 7)),
                                       (4, (8, 9, 12)), (8, (10, 11, 13))) if tag in tags)
        lane, cast, spec, at, h256, h128, add, plus, tail, inner = LANES[width]
        prefix += [
            ("06001EBA", "IL_" + cast, spec, "06008362", "service"),
            ("06001EBA", "IL_" + at, lane, lane, "enter"),
            (lane, "IL_0005", "0600531F", "0600531F", "service"),
            (lane, "IL_" + h256, "06006D20", "06006D20", "service"),
            (lane, "IL_" + h128, "06004F37", "06004F37", "service"),
        ]
        if width == 1:
            wide, narrow, length = WORDS[length]
            prefix += byte_pair(True) * wide + byte_pair(False) * narrow
            if not length:
                return prefix
        prefix += [(lane, "IL_" + add, plus, "06008364", "service"),
                   (lane, "IL_" + tail, inner, "06001EBB", "enter")]
    return prefix + [e for e in scalar(code, length) if e[0] == "06001EBB"]


def audit(image, digest_value, trace, frames):
    require(not native(trace), "unexpected native reverse")
    calls, exits, sites = [], [], {}
    selected = [f for f in frames if f.row[7] == "System.Array::Reverse"]
    expected = ((name, step) for name, steps in CASES.items() for _ in INPUTS for step in steps)
    for f, (name, (tag, code, length)) in zip(selected, expected, strict=True):
        root, source, method, pc, operand, target, token, full = f.row
        want, signature = ROOTS[code]
        require(root == "Entry::" + name and source == digest_value and target == CORE and
                token == want and operand.startswith("2B"), "wrong reverse binding " + name)
        raw, ref = image.site(method, pc, operand)
        require(raw.startswith("28") and ref == ("Reverse", signature, f"0a01{tag:02x}"),
                "wrong MethodSpec " + name + " " + repr(ref))
        require(sites.setdefault((tag, code), operand) == operand, "duplicate MethodSpec " + name)
        fault = FAULTS[name] if length is None else None
        require(f.outcome == ("unwind" if fault else "return"), "wrong outcome " + name)
        calls.append((root, pc, "28", operand, root, method))
        exits.append((full, pc, "20001" if fault else "20000", token, root, method))
        nested = list(f.events())[1:-1]
        require(all(e.row[:2] == (root, CORE) and e.row[5] == CORE for e in nested), "foreign reverse edge")
        require([e.row[2:4] for e in nested if e.event == "throw"] == ([fault] if fault else []),
                "wrong throw origin " + name)
        edges = [(*e.row[2:5], e.row[6], e.event) for e in nested if e.event in ("enter", "service")]
        if fault:
            require(edges and edges[0][0] == token and edges[0][3:] == (fault[0], "enter") and
                    not any(e[3] in ("06007BA9", "06001EBA", "06001EBB") for e in edges),
                    "reverse ran past a failed guard")
        else:
            require(edges == path(tag, code, length), f"wrong reverse path {name} {length}")
    starts = set(calls)
    require(len(set(sites.values())) == 26 and [tuple(r) for r in trace if tuple(r) in starts] == calls and
            [tuple(r) for r in trace if r[2] in ("20000", "20001") and r[0] == "System.Array::Reverse"] == exits,
            "unpaired reverse call")
    require(sum(r[2] == "10079" for r in trace) == 15, "missing collections")
    return sites


def wrong_type(image, operand, out, caller):
    # The storage width stays 4 bytes but a float[] cannot satisfy Reverse<int>.
    at = image.streams["#Blob"][0] + image.row(43, int(operand[2:], 16))[1]
    data = bytearray(image.data)
    require(data[at:at + 4] == bytes.fromhex("030a010c"), "unexpected Single MethodSpec")
    data[at + 3] = 8
    changed = out / operand / caller.name
    changed.parent.mkdir()
    changed.write_bytes(data)
    return changed


def verify(hosts, runtime, out, source):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    loads = [runtime / name for name in images]
    require(all(digest(p) == images[p.name] for p in loads), "unexpected framework")
    caller, rows = reference(out, "ArrayReverseTypes", source.read_text(encoding="utf-8"), tuple(CASES))
    image = Image(caller, digest(caller))
    try:
        for label, fx in (("forward", loads), ("reverse", loads[::-1])):
            trace, frames = run(hosts, fx, out, caller, label, rows)
            sites = audit(image, digest(caller), trace, frames)
        mutations = {
            "Short": wrong_length(image, sites[6, "S"], ROOTS["S"][1], out, caller),
            "Single": wrong_type(image, sites[12, "A"], out, caller),
        }
        for name, changed in mutations.items():
            # MemberRef signature rejection differs from invalid caller stack IL.
            expected = 3 if name == "Single" else 5
            actual, trace, frames = capture(hosts, loads, out, changed, "bad" + name, (name,), rows)
            require(not trace and not frames and all(actual[name, x][1] == expected for x in INPUTS),
                    "wrong reverse type accepted " + name)
    finally:
        image.close()
    actual, trace, frames = capture(hosts, [], out, caller, "legacy", tuple(CASES), rows)
    require(not trace and not frames and all(code == 5 for _, code in actual.values()),
            "unexpected unregistered reverse")
    print("PASS per order 90 values, 26 closed tokens, 200 reverse calls, 170 layout queries, 15 unwinds")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("ArrayReverseTypes.cs.in"))
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.source.resolve())
