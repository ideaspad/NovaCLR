"""Check List<int> removal, moves, guard order and cursor invalidation on both hosts."""
import argparse
from collections import Counter
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from joint_pe import Image
from list_add import COLLECTIONS
from list_add_linked import reference, run
from list_search_linked import LIST, check_path
from migration import require


# Uppercase and lowercase represent call and callvirt, respectively.
PATHS = {
    "Direct": "RRAWP", "Mixed": "aARrwW", "Shift": "w", "Tail": "ww", "Unchanged": "ww",
    "BadIndex": "w", "BadCount": "w", "BadWindow": "ww", "DirectWindow": "W", "DirectAt": "A",
    "DirectNull": "P", "Predicate": "pP", "NoHit": "rpa", "Blocks": "ww", "Interface": "a",
}
ROOTS = {
    "R": ("0600A47E", LIST + "Remove"), "A": ("0600A481", LIST + "RemoveAt"),
    "W": ("0600A482", LIST + "RemoveRange"), "P": ("0600A480", LIST + "RemoveAll"),
}
FAULTS = {
    "BadIndex": ("06002455", "IL_0009"), "BadCount": ("06002476", "IL_0007"),
    "BadWindow": ("0600246F", "IL_0006"), "DirectWindow": ("0600246F", "IL_0006"),
    "DirectAt": ("06002452", "IL_0008"), "DirectNull": ("06002473", "IL_000B"),
}
SLOTS = {"0000000F", "00000010", "00000011", "00000034"}


def verify_range(nested, name, index, failed):
    path = [(e.row[6], e.event) for e in nested if e.event in ("enter", "service")]
    if failed and name in ("BadWindow", "DirectWindow"):
        require(path == [("0600246F", "enter"), ("060024AE", "enter"), ("060024BE", "enter"),
                         ("060020C5", "enter"), ("06001F56", "service"), ("06000C87", "service")],
                "missing ArgumentException factory or invalid offset resource")
    empty = name == "Unchanged" or (name, index) == ("Mixed", 5)
    move = not failed and not empty and name != "Tail"
    edges = [(e.row[2:7], e.event) for e in nested if e.row[6] in
             ("0600027F", "06001EAB", "06008134", "06000287") and e.event in ("enter", "service")]
    expected = []
    if move:
        expected += [(("0600A482", "IL_005B", "0600027F", CORE, "0600027F"), "enter"),
                     (("0600027F", "IL_00A2", "06001EAB", CORE, "06001EAB"), "enter")]
    if not failed and not empty:
        expected.append((("0600A482", "IL_006E", "2B0004B4", CORE, "06008134"), "service"))
    require(edges == expected, "unexpected range move or clear in " + name)


def audit(image, caller, trace, frames):
    require(not any(r[2] == "10044" or (r[2] == "100B8" and r[3] in SLOTS) for r in trace),
            "native search or removal")
    expected = [(name, i, s) for name, path in PATHS.items() for _ in INPUTS for i, s in enumerate(path)]
    selected = [f for f in frames if f.row[6:] in ROOTS.values()]
    calls, exits = [], []
    shared = {}
    listeners, copies = Counter(), Counter()
    comparisons = 0
    for f, (name, index, step) in zip(selected, expected, strict=True):
        root, source, method, pc, operand, target, token, full = f.row
        code = step.upper()
        opcode = "28" if step.isupper() else "6F"
        fault = FAULTS.get(name) if index == 0 else None
        require(root == "Entry::" + name and source == caller and target == CORE and
                (token, full) == ROOTS[code] and operand.startswith("0A"), "wrong removal entry " + name)
        raw, ref = image.site(method, pc, operand)
        require(raw.startswith(opcode.lower()) and ref[0] == full.split("::")[1], "wrong removal site")
        if name in ("Mixed", "Predicate"):
            require(shared.setdefault((name, code), operand) == operand, "expected shared MemberRef")
        calls.append((root, pc, opcode, operand, root, method))
        exits.append((full, pc, "20001" if fault else "20000", token, root, method))
        require(f.outcome == ("unwind" if fault else "return"), "wrong removal outcome " + name)
        nested = list(f.events())[1:-1]
        require([e.row[2:4] for e in nested if e.event == "throw"] == ([fault] if fault else []),
                "wrong throw origin " + name)
        if code == "R":
            comparisons += check_path(f, caller, name, code)
            removed = [e.row[2:5] for e in nested if e.row[6] == "0600A481" and e.event == "enter"]
            hit = name == "Mixed" or (name, index) == ("Direct", 0)
            require(removed == ([("0600A47E", "IL_000E", "0A002063")] if hit else []), "missing RemoveAt")
        if code == "W":
            verify_range(nested, name, index, fault)
        for e in nested:
            row = e.row
            if row[6] == "0600027F" and e.event == "enter":
                copies[row[2:4]] += 1
            if e.event.startswith("callback"):
                require(code == "P" and row[1:3] == (CORE, token) and row[3] in ("IL_0028", "IL_005A") and
                        row[4:6] == ("0A00202D", caller) and image.method(row[6]).full_name ==
                        row[7] == "Entry::Negative", "wrong RemoveAll callback")
                listeners[name, e.event] += 1
    sites = set(calls)
    require([tuple(r) for r in trace if tuple(r) in sites] == calls and
            [tuple(r) for r in trace if r[2] in ("20000", "20001") and
             (r[3], r[0]) in ROOTS.values()] == exits, "unpaired removal call")
    require(comparisons == 45 and copies == {("0600A481", "IL_003D"): 30, ("0600A482", "IL_005B"): 30},
            "wrong scalar comparison or copy count")
    require(listeners == {(name, event): count for name, count in (("Direct", 20), ("Predicate", 40), ("NoHit", 15))
                          for event in ("callback", "callback-return")} and
            sum(r[2] == "10079" for r in trace) == 85, "missing callbacks or collections")
    cursors = [f for f in frames if f.row[6] == "0600A48F" and f.outcome == "unwind"]
    require(Counter(f.row[0] for f in cursors) == {"Entry::" + name: 5 for name in
            ("Shift", "Tail", "Predicate", "NoHit")} and all(
                [e.row[2:4] for e in f.events() if e.event == "throw"] == [("06002495", "IL_000A")]
                for f in cursors), "wrong cursor invalidation")
    return next(site for site in calls if site[0] == "Entry::Interface"), shared["Mixed", "W"]


def direct_interface(image, site, out, caller):
    _, pc, opcode, member, _, method = site
    start = image.offset(image.method(method).rva)
    start += 1 if image.data[start] & 3 == 2 else 4 * (image.u16(start) >> 12)
    at = start + int(pc[3:], 16)
    require(opcode == "6F" and image.data[at] == 0x6f and image.reference(member)[0] == "RemoveAt",
            "unexpected interface site")
    data = bytearray(image.data)
    data[at] = 0x28
    changed = out / caller.name
    changed.write_bytes(data)
    return changed


def wrong_count_type(image, member, out, caller):
    # A stack I4 is also used for UInt32. Method lookup still needs the exact type.
    require(image.reference(member) == ("RemoveRange", "2002010808", ""), "unexpected range signature")
    blob = image.row(10, int(member[2:], 16))[2]
    at = image.streams["#Blob"][0] + blob
    data = bytearray(image.data)
    require(data[at:at + 6] == bytes.fromhex("052002010808"), "unexpected range signature blob")
    data[at + 5] = 0x09
    changed = out / "wrong" / caller.name
    changed.parent.mkdir()
    changed.write_bytes(data)
    return changed


def verify(hosts, runtime, out, source):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    loads = [runtime / name for name in images]
    require(all(digest(p) == images[p.name] for p in loads), "unexpected framework")
    caller, rows = reference(out, "ListRemoval", source.read_text(encoding="utf-8"), tuple(PATHS))
    image = Image(caller, digest(caller))
    try:
        for label, fx in (("forward", loads), ("reverse", loads[::-1])):
            trace, frames = run(hosts, fx, out, caller, label, rows)
            site, member = audit(image, digest(caller), trace, frames)
        changed = direct_interface(image, site, out, caller)
        wrong = wrong_count_type(image, member, out, caller)
    finally:
        image.close()
    actual, trace, frames = capture(hosts, loads, out, changed, "bad", ("Interface",), rows)
    details = (out / "bad.priority_plain.log").read_text(encoding="utf-8")
    require(not trace and not frames and all(actual["Interface", x][1] == 3 for x in INPUTS)
            and details.count("invalid linked list signature") == len(INPUTS), "abstract direct call executed")
    names = ("Shift", "DirectWindow")
    actual, trace, frames = capture(hosts, loads, out, wrong, "signature", names, rows)
    details = (out / "signature.priority_plain.log").read_text(encoding="utf-8")
    require(not trace and not frames and all(actual[k, x][1] == 5 for k in names for x in INPUTS)
            and details.count("missing managed method signature") == len(names) * len(INPUTS),
            "wrong RemoveRange signature accepted")
    legacy = {k: rows[k] for k in ("Direct", "Mixed", "Shift", "Tail", "Unchanged", "NoHit")}
    trace, frames = run(hosts, [], out, caller, "legacy", legacy)
    require(not frames and sum(r[2] == "100B8" and r[3] in SLOTS for r in trace) == 95,
            "unregistered list removal changed")
    print("PASS per order 75 values, 60 direct and 95 virtual removals, 60 moves, 75 callbacks, 20 invalidations")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("ListRemoval.cs.in"))
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.source.resolve())
