"""Check floating List<T> search and its closed Array<T> comparer on x64 .NET 10.0.14."""
import argparse
from collections import Counter
from contextlib import closing
from pathlib import Path

from array_search_floating import compare_path, sequence
from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from joint_pe import Image
from list_add import COLLECTIONS
from list_add_linked import LIST, check_add, reference
from list_direct_search import ROOTS, SLOTS
from list_predicate_linked import reverse_path
from migration import require
from time_comparers import bindings, type_ref


NAMES = ("Single", "Double", "Mixed", "Precision", "Empty", "Null", "Count", "Start", "Capacity", "First")
SEARCH = {key: ROOTS[key] for key in "CISRXYZ"}
SEARCH["A"] = ("060002D3", "System.Array::LastIndexOf")
FAULTS = {"Count": ("0600245A", "IL_0008"), "Start": ("06002476", "IL_0007"),
          "Capacity": ("06002476", "IL_0007")}
SETUP = {
    "0600A440": ".ctor", "0600A441": ".ctor", "0600A445": "get_Count",
    "0600A443": "get_Capacity", "0600A450": "Add",
}


def searches(name, x):
    # Each row is the element, overload, visited elements, NaN needle and match.
    # None denotes short-circuiting before the original Array<T> call.
    if name in ("Single", "Double", "Precision"):
        operations = dict(zip("ABCabc", "ISRXYZ", strict=True))
        for tag, op, visits, nan, hit in sequence(name, x):
            yield tag, operations[op], visits, nan, hit
        if name == "Single":
            yield 12, "C", 3, True, True
        if name == "Double":
            yield 13, "C", 2, False, True
    elif name == "Mixed":
        steps = 1 if x == 1 else 2 if x == 0 else 4
        yield 12, "I", steps, False, True
        yield 13, "I", steps, False, True
        yield 8, "X", 1, False, True
        yield 13, "X", 2, True, True
        yield 13, "A", 1, True, True
        yield 12, "X", 2, True, True
    elif name == "Empty":
        yield 12, "C", None, False, False
        yield 13, "C", 1, True, False
        yield 12, "Z", None, True, False
        yield 12, "I", 0, False, False
        yield 13, "R", 0, False, False
        yield 13, "Z", 0, False, False
    elif name == "Count":
        yield 12, "R", None, False, False
        yield 12, "X", 2, True, True
    elif name == "Start":
        yield 13, "Z", None, False, False
        yield 13, "I", 1, True, True
    elif name == "Capacity":
        yield 13, "X", None, False, False
    elif name == "First":
        yield 12, "C", 1, True, False
        yield 13, "I", 1, False, True


def member(image, core, frame):
    _, _, method, pc, operand, target, token, full = frame.row
    raw, ref = image.site(method, pc, operand)
    callee = core.method(token)
    require(target == CORE and callee.full_name == full and callee.ordinary_il(), "unexpected CoreLib target")
    if token == "060002D3":
        require(raw.startswith("28") and ref == ("LastIndexOf", "100102081d1e001e00", "0a010d"),
                "wrong mixed array closure")
        return 13, "28"
    require(operand.startswith("0A") and ref == (callee.name, callee.signature.hex(), ""), "wrong list MemberRef")
    parent = image.row(10, int(operand[2:], 16))[0]
    require(parent & 7 == 4, "list requires a TypeSpec")
    spec = image.blob(image.row(27, parent >> 3)[0])
    require(len(spec) == 5 and spec[:2].hex() == "1512" and spec[2] & 3 == 1 and spec[3] == 1 and
            type_ref(image, spec[2] >> 2, "System.Collections") == "List`1" and spec[4] in (8, 12, 13),
            "wrong list element")
    require(raw[:2] in (("73",) if callee.name == ".ctor" else ("28", "6f")), "wrong list opcode")
    return spec[4], raw[:2].upper()


def search_path(core, nested, initialized, name, step):
    tag, op, visits, nan, hit = step
    path = [e for e in nested if e.event in ("enter", "service")]
    if visits is None:
        require(not any(e.row[6] in ("060002CF", "060002D5", "06008110", "0600A2BE") for e in path),
                "search ran after a failed guard or empty shortcut")
        return
    if tag == 8:
        require(reverse_path(nested, True) == visits, "mixed integer control")
        return
    back = op in "XYZA"
    prefix = []
    if op == "C":
        prefix.append(("0600A459", "IL_000A", "0A002052", "0600A474"))
    if op == "A":
        prefix.append(("060002D3", "IL_0013", "2B000069", "060002D5"))
    elif back:
        if op in "XY":
            via = "IL_001A" if op == "X" else "IL_0014"
            prefix.append((SEARCH[op][0], via, "0A002062", "0600A47D"))
        prefix.extend([("0600A47D", site, "0A002050", "0600A445") for site in ("IL_0001", "IL_0012")])
        prefix.append(("0600A47D", "IL_005A", "2B001382", "060002D5"))
    else:
        code = "I" if op == "C" else op
        at = {"I": "000E", "S": "001E", "R": "002B"}[code]
        prefix.append((SEARCH[code][0], "IL_" + at, "2B00021D", "060002CF"))
    require([(*e.row[2:5], e.row[6]) for e in path[:len(prefix)] if e.event == "enter"] == prefix,
            "wrong array delegation " + name)
    compare_path(core, path[len(prefix):], tag, back, visits, nan, hit, initialized)


def audit(image, core, caller, trace, frames):
    require(not any(r[2] in ("10044", "10045") or (r[2] == "100B8" and r[3] in SLOTS) for r in trace),
            "native search")
    require(Counter(r[4] for r in trace if r[2] == "10079") == {"Entry::Mixed": 5}, "missing GC")
    require(Counter((r[4], r[3]) for r in trace if r[2] == "100B8") == {("Entry::Mixed", "00000001"): 5},
            "unexpected legacy list path")
    selected = [f for f in frames if f.row[7].startswith(LIST) or f.row[6] == "060002D3"]
    expected = [(n, step) for n in NAMES for x in INPUTS for step in searches(n, x)]
    initialized, calls, ends, sites = set(), [], [], {}
    setup, visited, comparisons = Counter(), 0, 0
    for f in selected:
        root, source, method, pc, operand, _, token, full = f.row
        name = root.removeprefix("Entry::")
        tag, opcode = member(image, core, f)
        require(source == caller and image.method(method).full_name == root, "foreign caller")
        require(sites.setdefault((tag, token), operand) == operand, "inconsistent MemberRef")
        nested = list(f.events())[1:-1]
        require(all(e.row[:2] == (root, CORE) and e.row[5] == CORE for e in nested), "foreign dependency")
        fault = None
        if token in SETUP:
            require(full == LIST + SETUP[token], "wrong constructor, add or reader")
            setup[tag, token] += 1
            if token in ("0600A440", "0600A441"):
                if name == "Capacity" and tag == 12:
                    fault = FAULTS[name]
                require([e.event for e in nested if e.row[6] == "060006ED"] == ["enter", "return"],
                        "missing Object constructor")
            elif token == "0600A450":
                targets = [e.row[6] for e in nested]
                route = "copy" if "0600027E" in targets else "empty" if "0600A451" in targets else "fast"
                check_add(f, caller, route)
                if route == "copy":
                    setup[tag, "copy"] += 1
            else:
                require(not nested, "unexpected reader dependency")
        else:
            wanted, step = expected[visited]
            visited += 1
            require(wanted == name and step[0] == tag and SEARCH[step[1]] == (token, full), "wrong search closure")
            if name in ("Start", "Count") and step[2] is None:
                fault = FAULTS[name]
            search_path(core, nested, initialized, name, step)
            comparisons += sum(e.event == "enter" and e.row[6] in ("0600121E", "06001DA6") for e in nested)
        require(f.outcome == ("unwind" if fault else "return") and
                [e.row[2:4] for e in nested if e.event == "throw"] == ([fault] if fault else []),
                "wrong outcome or exception origin")
        calls.append((root, pc, opcode, operand, root, method))
        ends.append((full, pc, "20001" if fault else "20000", token, root, method))
    require(visited == len(expected) and comparisons == 316 and initialized == {12, 13}, "incomplete search graph")
    require(setup == {(12, "0600A440"): 15, (12, "0600A441"): 15, (12, "0600A450"): 75,
                      (13, "0600A440"): 25, (13, "0600A441"): 10, (13, "0600A450"): 105,
                      (8, "0600A450"): 20, (12, "copy"): 5, (13, "copy"): 15,
                      **{(t, k): 5 for t in (12, 13) for k in ("0600A445", "0600A443")}}, "wrong setup path")
    starts, exits = set(calls), set(ends)
    require([tuple(r) for r in trace if tuple(r) in starts] == calls and
            [tuple(r) for r in trace if tuple(r) in exits] == ends, "unpaired dispatch")
    null = [r for r in trace if r[4] == "Entry::Null"]
    require(len(null) == 5 and all(r[2:4] == ["6F", sites[13, "0600A47D"]] for r in null),
            "null receiver entered the body")
    return sites, selected


def wrong_owner(out, image, caller, sites, selected):
    # Keep signatures and the selected MethodDef, substitute only the declaring type.
    replace = {"Entry::Single": "0600A474", "Entry::Double": "0600A445",
               "Entry::Mixed": "0600A450", "Entry::Precision": "0600A440"}
    data = bytearray(image.data)
    for f in selected:
        root, _, method, pc, operand, _, token, _ = f.row
        if replace.get(root) != token:
            continue
        other = sites[13 if operand == sites[12, token] else 12, token]
        body = image.method(method)
        start = image.offset(body.rva)
        start += 1 if data[start] & 3 == 2 else 4 * (image.u16(start) >> 12)
        at = start + int(pc[3:], 16) + 1
        require(int.from_bytes(data[at:at + 4], "little") == int(operand, 16), "wrong call site")
        data[at:at + 4] = int(other, 16).to_bytes(4, "little")
        del replace[root]
    require(not replace, "missing mutation sites")
    changed = out / caller.name
    changed.write_bytes(data)
    return changed


def verify(hosts, runtime, out, source):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    loads = [runtime / name for name in images]
    require(all(digest(p) == images[p.name] for p in loads), "unexpected framework")
    caller, rows = reference(out, "ListSearchFloating", source.read_text(encoding="utf-8"), NAMES)
    with closing(Image(caller, digest(caller))) as image, closing(Image(loads[1], CORE)) as core:
        for label, fx in (("forward", loads), ("reverse", loads[::-1])):
            values, trace, frames = capture(hosts, fx, out, caller, label, NAMES, rows, **bindings(core))
            require(all(values[n, x] == (v, 0) for n in NAMES for x, v in zip(INPUTS, rows[n], strict=True)),
                    label + " unexpected results")
            sites, selected = audit(image, core, digest(caller), trace, frames)
        changed = wrong_owner(out, image, caller, sites, selected)
    values, trace, frames = capture(hosts, loads, out, changed, "wrong-owner", NAMES[:4], rows)
    require(not trace and not frames and all(code == 3 for _, code in values.values()), "wrong owner accepted")
    for label, fx in (("legacy", []), ("no-collections", loads[:-1]),
                      ("no-core", [loads[0], loads[-1]]), ("no-runtime", loads[1:])):
        values, trace, frames = capture(hosts, fx, out, caller, label, NAMES, rows)
        require(not trace and not frames and all(code == 5 for _, code in values.values()), label + " fallback")
    print("PASS per order 50 values, 316 floating comparisons, two closed initializers, 20 copies, 15 unwinds")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("ListSearchFloating.cs.in"))
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.source.resolve())
