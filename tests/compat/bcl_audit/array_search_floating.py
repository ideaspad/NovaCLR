"""Check the two floating EqualityComparer<T> closures reached from Array search."""
import argparse
from collections import Counter
from contextlib import closing
from pathlib import Path

from array_search_types import TOKENS, mutate
from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from joint_pe import Image
from list_add import COLLECTIONS
from list_add_linked import reference
from migration import require
from time_comparers import bindings, check_edge, check_initialization


NAMES = ("Single", "Double", "Mixed", "Precision", "Empty", "Null", "Count", "Start")
FAULTS = {"Null": ("06002473", "IL_000B"), "Count": ("0600245A", "IL_0008"), "Start": ("06002459", "IL_0007")}


def sequence(name, x):
    # Order in the fixture, number of visited elements, needle is NaN,
    # and whether the search succeeded. None marks an invalid argument.
    if name in ("Single", "Double"):
        tag, order = (12, "AaBbCc") if name == "Single" else (13, "aAbBcC")
        return [(tag, c, n, n != 1, True) for c, n in zip(order, (3, 3, 1, 1, 2, 2))]
    if name == "Mixed":
        n = 1 if x == 1 else 2 if x == 0 else 4
        return [(12, "A", n, False, True), (13, "A", n, False, True),
                (13, "a", 3, True, True), (12, "a", 2, True, True)]
    if name == "Precision":
        return [(13, "A", 3, False, True), (13, "a", 3, False, True), (13, "A", 2, False, True),
                (13, "a", 5, False, False), (13, "A", 1 if x == 1 else 5, False, x == 1)]
    if name == "Empty":
        return [(tag, c, 0, False, False) for tag, c in ((12, "a"), (12, "A"), (13, "C"), (13, "c"))]
    fault = (12 if name == "Count" else 13, "C" if name == "Count" else "c", None, False, False)
    return {"Null": [fault], "Count": [fault, (12, "a", 2, True, True)],
            "Start": [fault, (13, "A", 1, True, True)]}[name]


def compare_path(core, events, tag, back, count, nan, hit, initialized):
    caller, virtual_call, method, at = (("060002D5", "0A000078", "0600A2CC", "IL_0049") if back else
                                        ("060002CF", "0A000077", "0600A2CB", "IL_0047"))
    equal, isnan = ("06001DA6", "06001D95") if tag == 12 else ("0600121E", "0600120D")
    first, getter, dispatch = ("003F", "0135", "013E") if back else ("0021", "00F3", "00FC")
    prefix = [(caller, "IL_" + first, "2B000054", "06008110", "service"),
              (caller, "IL_" + getter, "0A000076", "0600A2BE", "enter")]
    edges = [(*e.row[2:5], e.row[6], e.event) for e in events]
    require(edges[:2] == prefix, "missing bitwise check or closed getter")
    pos = edges.index((caller, "IL_" + dispatch, virtual_call, method, "enter"))
    if tag in initialized:
        require(pos == 2, "default was initialized twice")
    else:
        calls, services = [], Counter()
        for e in events[2:pos]:
            check_edge(core, e)
            rid = int(e.row[6][2:], 16)
            if e.event == "service":
                services[rid] += 1
            else:
                calls.append(rid)
        check_initialization(calls, services, True)
        initialized.add(tag)
    expected = []
    for i in range(count):
        expected.append((method, at, "0A001B80", equal, "enter"))
        if nan or not hit or i + 1 < count:
            expected.append((equal, "IL_0008", isnan, isnan, "enter"))
        if nan:
            expected.append((equal, "IL_0011", isnan, isnan, "enter"))
    require(edges[pos + 1:] == expected, f"wrong floating Equals path {tag} {count} {nan}")


def audit(image, core, caller, trace, frames):
    require(not any(r[2] in ("10044", "10045") for r in trace), "native search")
    expected = ((name, step) for name in NAMES for x in INPUTS for step in sequence(name, x))
    selected = [f for f in frames if f.row[6] in TOKENS.values() and
                image.reference(f.row[4])[2] != "0a0108"]
    sites, calls, exits, initialized = {}, [], [], set()
    for f, (name, (tag, code, count, nan, hit)) in zip(selected, expected, strict=True):
        root, source, method, pc, operand, target, token, full = f.row
        back = code.islower()
        operation = "LastIndexOf" if back else "IndexOf"
        require(root == "Entry::" + name and source == caller and target == CORE and token == TOKENS[code] and
                full == "System.Array::" + operation and operand.startswith("2B"), "wrong search root")
        raw, ref = image.site(method, pc, operand)
        n = "ABC".index(code.upper())
        signature = f"10010{n + 2}081d1e001e00" + "08" * n
        require(raw.startswith("28") and ref == (operation, signature, f"0a01{tag:02x}"), "wrong MethodSpec")
        require(sites.setdefault((tag, code), operand) == operand, "inconsistent closed operand")
        fault = FAULTS[name] if count is None else None
        require(f.outcome == ("unwind" if fault else "return"), "wrong outcome")
        calls.append((root, pc, "28", operand, root, method))
        exits.append((full, pc, "20001" if fault else "20000", token, root, method))
        inner = list(f.events())[1:-1]
        require(all(e.row[:2] == (root, CORE) and e.row[5] == CORE for e in inner), "foreign edge")
        require([e.row[2:4] for e in inner if e.event == "throw"] == ([fault] if fault else []), "wrong origin")
        path = [e for e in inner if e.event in ("enter", "service")]
        if fault:
            require(path[0].row[6] == fault[0] and not any(e.row[6] in ("06008110", "0600A2BE") for e in path),
                    "comparer reached after failed guard")
            continue
        if code in "ABab":
            via = {"A": "000F", "B": "0011", "a": "0013", "b": "0016"}[code]
            e = path.pop(0)
            require(e.event == "enter" and e.row[2:7] == (token, "IL_" + via, "2B000069" if back else "2B000053",
                    CORE, TOKENS["c" if back else "C"]), "wrong array delegation")
        if name == "Empty" and code == "a":
            require(not path, "empty backward search reached a comparer")
        else:
            compare_path(core, path, tag, back, count, nan, hit, initialized)
    require(initialized == {12, 13} and len(set(sites.values())) == 12, "incomplete closures")
    starts, ends = set(calls), set(exits)
    require([tuple(r) for r in trace if tuple(r) in starts] == calls and
            [tuple(r) for r in trace if tuple(r) in ends] == exits, "unpaired search")
    require(sum(r[2] == "10079" for r in trace) == 5, "missing GC")
    return sites


def verify(hosts, runtime, out, source):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    loads = [runtime / n for n in images]
    require(all(digest(p) == images[p.name] for p in loads), "unexpected runtime")
    caller, rows = reference(out, "ArraySearchFloating", source.read_text(encoding="utf-8"), NAMES)
    with closing(Image(caller, digest(caller))) as image, closing(Image(loads[1], CORE)) as core:
        for label, fx in (("forward", loads), ("reverse", loads[::-1])):
            actual, trace, frames = capture(hosts, fx, out, caller, label, NAMES, rows, **bindings(core))
            require(all(actual[n, x] == (v, 0) for n in NAMES for x, v in zip(INPUTS, rows[n], strict=True)),
                    label + " returned unexpected results")
            sites = audit(image, core, digest(caller), trace, frames)
        for method, old, new, code in (("Single", 12, 13, 3), ("Double", 13, 14, 5)):
            changed = mutate(image, sites[old, "A"], old, new, out, caller)
            actual, trace, frames = capture(hosts, loads, out, changed, "bad" + method, (method,), rows)
            require(not trace and not frames and all(actual[method, x][1] == code for x in INPUTS),
                    "wrong array type accepted")
    actual, trace, frames = capture(hosts, [], out, caller, "legacy", NAMES, rows)
    require(not trace and not frames and all(status == 5 for _, status in actual.values()), "unexpected fallback")
    print("PASS per order 40 values, 12 MethodSpecs, two closed initializers, 130 comparer calls, 15 unwinds")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("ArraySearchFloating.cs.in"))
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.source.resolve())
