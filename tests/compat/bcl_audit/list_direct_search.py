"""Check List<int> search call and callvirt through .NET 10.0.14 and both private hosts."""
import argparse
from collections import Counter
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from joint_pe import Image
from list_add import COLLECTIONS
from list_add_linked import reference, run
import list_predicate_linked as predicate
import list_search_linked as search
from migration import require


# Uppercase is a direct call on a new object. Lowercase is callvirt.
PATHS = {
    "Empty": "CIX", "Forward": "SRC", "Backward": "XYZ", "DirectFirst": "Rr", "VirtualFirst": "zZ",
    "Guard": "RR", "Predicates": "KN", "NullMatch": "Q", "PredicateRanges": "QJLM",
    "ListenerThrows": "QL", "Interface": "i",
}
FORWARD = {"C": "C", "I": "I", "S": "S", "R": "L"}
ROOTS = {k: search.ROOTS[v] for k, v in FORWARD.items()}
ROOTS.update({k: predicate.ROOTS[k] for k in "XYZJKLMN"}, Q=predicate.ROOTS["I"])
SLOTS = {"00000013", "00000014", "00000015", "00000031", "00000032"}


def audit(image, caller, trace, frames):
    require(not any(row[2] == "10044" or (row[2] == "100B8" and row[3] in SLOTS)
                    for row in trace), "native list or array search")
    expected = [(name, i, step) for name, path in PATHS.items() for _ in INPUTS for i, step in enumerate(path)]
    selected = [f for f in frames if f.row[6:] in ROOTS.values()]
    calls, exits = [], []
    comparisons = 0
    listeners = Counter()
    shared = {}
    for f, (name, index, step) in zip(selected, expected, strict=True):
        root, source, method, pc, operand, target, token, full = f.row
        code = step.upper()
        opcode = "28" if step.isupper() else "6F"
        failed = index == 0 and name in ("Guard", "NullMatch", "ListenerThrows")
        require(root == "Entry::" + name and source == caller and target == CORE and
                (token, full) == ROOTS[code] and operand.startswith("0A"), "wrong search entry " + name)
        raw, ref = image.site(method, pc, operand)
        require(raw.startswith(opcode.lower()) and ref[0] == full.split("::")[1], "wrong search instruction")
        if name in ("DirectFirst", "VirtualFirst"):
            require(shared.setdefault(name, operand) == operand, "two separate MemberRefs in " + name)
        require(f.outcome == ("unwind" if failed else "return"), "wrong search outcome " + name)
        calls.append((root, pc, opcode, operand, root, method))
        exits.append((full, pc, "20001" if failed else "20000", token, root, method))
        nested = list(f.events())[1:-1]
        if code in FORWARD:
            comparisons += search.check_path(f, caller, name, FORWARD[code], "0600245A" if failed else None)
        elif code in "XYZ":
            comparisons += predicate.reverse_path(nested, name != "Empty")
            arrays = [e.row[2:7] for e in nested if e.event == "enter" and e.row[6] == "060002D5"]
            require(arrays == ([] if name == "Empty" else [
                ("0600A47D", "IL_005A", "2B001382", CORE, "060002D5")]), "wrong reverse array edge")
        else:
            throws = [e.row[2:4] for e in nested if e.event == "throw"]
            require(throws == ([predicate.FAULTS["NullMatch"]] if name == "NullMatch" else []),
                    "wrong predicate throw")
            for event in nested:
                if event.event.startswith("callback"):
                    row = event.row
                    require(row[1] == CORE and row[2:4] in predicate.SITES and row[4] == "0A00202D" and
                            row[5] == caller and image.method(row[6]).full_name == row[7], "wrong predicate target")
                    listeners[row[7], event.event] += 1
    sites = set(calls)
    require([tuple(r) for r in trace if tuple(r) in sites] == calls and
            [tuple(r) for r in trace if r[2] in ("20000", "20001") and
             (r[3], r[0]) in ROOTS.values()] == exits, "unpaired search call")
    require(comparisons == 90 and listeners == {
        ("Entry::Positive", "callback"): 55, ("Entry::Positive", "callback-return"): 55,
        ("Entry::Reject", "callback"): 5, ("Entry::Reject", "callback-unwind"): 5,
    }, "wrong comparison or callback result")
    require(Counter(r[4] for r in trace if r[2] == "10079") ==
            {"Entry::Predicates": 21, "Entry::PredicateRanges": 26, "Entry::ListenerThrows": 13},
            "missing predicate collections")
    return next(site for site in calls if site[0] == "Entry::Interface")


def direct_interface(image, site, out, caller):
    # Replace only the opcode on an interface MemberRef. The implementation
    # is valid on List<int>, but a direct call to the abstract slot is not.
    _, pc, opcode, member, _, method = site
    body = image.method(method)
    start = image.offset(body.rva)
    start += 1 if image.data[start] & 3 == 2 else 4 * (image.u16(start) >> 12)
    at = start + int(pc[3:], 16)
    require(opcode == "6F" and image.data[at] == 0x6f and image.reference(member)[0] == "IndexOf",
            "unexpected interface site")
    data = bytearray(image.data)
    data[at] = 0x28
    changed = out / caller.name
    changed.write_bytes(data)
    return changed


def verify(hosts, runtime, out, source):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    loads = [runtime / name for name in images]
    require(all(digest(p) == images[p.name] for p in loads), "unexpected framework")
    caller, rows = reference(out, "ListDirectSearch", source.read_text(encoding="utf-8"), tuple(PATHS))
    image = Image(caller, digest(caller))
    try:
        for label, fx in (("forward", loads), ("reverse", loads[::-1])):
            trace, frames = run(hosts, fx, out, caller, label, rows)
            interface = audit(image, digest(caller), trace, frames)
        changed = direct_interface(image, interface, out, caller)
    finally:
        image.close()
    actual, trace, frames = capture(hosts, loads, out, changed, "bad", ("Interface",), rows)
    details = (out / "bad.priority_plain.log").read_text(encoding="utf-8")
    require(not trace and not frames and all(actual["Interface", x][1] == 3 for x in INPUTS)
            and details.count("invalid linked list signature") == len(INPUTS), "abstract direct call executed")
    legacy = {k: rows[k] for k in ("Empty", "Forward", "Backward", "DirectFirst", "VirtualFirst")}
    trace, frames = run(hosts, [], out, caller, "legacy", legacy)
    require(not frames and sum(r[2] == "100B8" and r[3] in SLOTS for r in trace) == 65,
            "unregistered list search changed")
    print("PASS per order 55 values, 110 direct and 15 virtual calls, 90 comparisons, 60 callbacks")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("ListDirectSearch.cs.in"))
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.source.resolve())
