"""Verify Int32 ElementAt overloads and original count, index and exception paths."""
import argparse
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))

from migration import require
from single_predicate import prepare as compile_cases
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, dependencies, hosts_run, read_rows, verify_host
from linked_events import LinkedEvent, LinkedFrame, parse_events


SOURCES = {
    "Array": "var a = new int[3]; a[0] = 19; a[1] = x; a[2] = -22;",
    "List": "var a = new List<int>(); a.Add(19); a.Add(x); a.Add(-22);",
}
INDICES = {
    "Raw": "x", "Head": "new Index(1, false)", "Middle": "^2", "Tail": "^1",
    "All": "^3", "Past": "^0", "Before": "^4", "Large": "^int.MaxValue",
}


def source():
    methods = {}
    for key, member in (("At", "ElementAt"), ("Default", "ElementAtOrDefault")):
        for kind, create in SOURCES.items():
            for index, expression in INDICES.items():
                name = key + kind + index
                call = f"q.{member}({expression})"
                methods[name] = f"""
        {create}
        IEnumerable<int> q = a;
        try {{ return {call}; }}
        catch (ArgumentOutOfRangeException e) {{
            return e.ParamName == "index" ? 500 + e.Message.Length : -190;
        }}"""
    text, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    return "using System.Collections.Generic;\n" + text, names


def prepare(out):
    return compile_cases(out, source, "ElementAtIndex")

ROOTS = {False: ("06000056", "06000057"), True: ("06000058", "06000059")}


def terminal_frames(dispatch, managed, dll):
    require(not any(r[2] == "1002F" and r[3] in ("0000000B", "0000000C") for r in dispatch),
            "legacy ElementAt")
    frames = [f for f in parse_events(managed) if isinstance(f, LinkedFrame) and f.row[5] == LINQ]
    members = {f.row[4]: f.row[6] for f in frames}
    require(len(members) == 4 and set(members.values()) == set(ROOTS[0] + ROOTS[1]) and
            all(f.row[1] == dll and f.row[4].startswith("2B") and members[f.row[4]] == f.row[6] for f in frames),
            "terminal MethodSpec identity")
    calls = [(r[4], r[5], r[1], r[3]) for r in dispatch if r[2] == "28" and r[3] in members]
    require(calls == [(f.row[0], f.row[2], f.row[3], f.row[4]) for f in frames], "terminal entry")
    exits = [(r[4], r[5], r[1], r[3], r[2]) for r in dispatch if r[0].startswith("System.Linq.Enumerable::ElementAt")
             and r[2] in ("20000", "20001")]
    require(exits == [(f.row[0], f.row[2], f.row[3], f.row[6], "20000" if f.outcome == "return" else "20001")
                      for f in frames], "terminal exit")
    return frames


def child(frame, slot, site, operand, image, token, thrown=False):
    require(slot < len(frame.children), frame.row[0] + " missing " + token)
    call = frame.children[slot]
    require(isinstance(call, LinkedFrame) and call.row[3:7] == (site, operand, image, token) and
            call.outcome == ("unwind" if thrown else "return"), frame.row[0] + " wrong " + token)
    return call


def integer_call(frame, default, index, tail, thrown):
    name = frame.row[0]
    require(frame.row[6] == ROOTS[default][index] and frame.outcome == ("unwind" if thrown else "return"),
            name + " wrong index overload")
    if not index:
        return frame
    require(len(frame.children) == 3 + tail, name + " expected direction, optional count, value and lookup")
    direction = child(frame, 0, "IL_000C", "0A00009E", CORE, "060015AF")
    value = child(frame, 1 + tail, "IL_002F" if tail else "IL_0016", "0A00009F", CORE, "060015AE")
    require(not direction.children and not value.children, name + " index field readers")
    return child(frame, 2 + tail, "IL_0035" if tail else "IL_001B", "2B00003D" if default else "2B000039",
                 LINQ, ROOTS[default][0], thrown)


def accessors(frame, default, index, tail, missing, image, count, item):
    name = frame.row[0]
    thrown = missing and not default
    body = integer_call(frame, default, index, tail, thrown)
    counts = []
    if tail:
        probe = child(frame, 1, "IL_0024", "2B00003A", LINQ, "0600004C")
        require(len(probe.children) == 1, name + " count without enumeration")
        counts.append(child(probe, 0, "IL_0016", "0A000048", image, count))
    require(len(body.children) == 1, name + " integer overload")
    if default:
        lookup = child(body, 0, "IL_000E", "2B00003C", LINQ, "0600005A")
        counts.append(child(lookup, 0, "IL_000D", "0A000048", image, count))
        require(len(lookup.children) == (1 if missing else 2), name + " unsigned bounds check")
        read = None if missing else child(lookup, 1, "IL_0026", "0A00009C", image, item)
    else:
        read = child(body, 0, "IL_0016", "0A00009C", image, item, thrown)
    return counts, read


def check_collection(frame, default, index, tail, missing, array):
    size, item = ("06000311", "06000312") if array else ("0600A445", "0600A44B")
    counts, read = accessors(frame, default, index, tail, missing, CORE, size, item)
    name = frame.row[0]
    for prop in counts + ([read] if read else []):
        thrown = prop.outcome == "unwind"
        require(len(prop.children) == int(array) + thrown, name + " accessor dependencies")
        if array:
            cast = prop.children[0]
            require(isinstance(cast, LinkedEvent) and cast.event == "service" and
                    cast.row[3:7] == ("IL_0001", "2B00008F", CORE, "06008361"), name + " array cast")
        if thrown:
            helper = child(prop, int(array), "IL_000D" if array else "IL_0009", "06002452", CORE, "06002452", True)
            path = [(e.event, *e.row[5:7]) for e in helper.events() if e.event not in ("return", "unwind")]
            require(path == [("enter", CORE, t) for t in ("06002452", "060024B3", "060024BD", "060024BE",
                                                           "06002151")] +
                    [("service", CORE, "06001F56"), ("service", CORE, "06000CA0"), ("throw", CORE, "06002452")],
                    name + " bounds parameter, message and constructor")
    return len(counts), int(read is not None)


def check_linq_error(helper, null=False):
    token = "06000555" if null else "06000556"
    ctor = ("0A000657", "06000C95") if null else ("0A000659", "06000C9F")
    path = [(e.event, *e.row[3:7]) for e in helper.events()][1:-1]
    require(path == [("enter", "IL_0001", "0600055E", LINQ, "0600055E"),
                     ("return", "IL_0001", "0600055E", LINQ, "0600055E"),
                     ("service", "IL_0006", ctor[0], CORE, ctor[1]),
                     ("throw", "IL_000B", "00000000", LINQ, token)], helper.row[0] + " LINQ argument error")


def validate(data, dispatch, managed, dll):
    require(not any(r[2] == "1002F" for r in dispatch), "legacy sequence operation")
    frames = terminal_frames(dispatch, managed, dll)
    pending = iter(frames)
    counts = items = errors = tails = 0
    for name in data:
        default = name.startswith("Default")
        array = "Array" in name
        case = name.split("Array" if array else "List", 1)[1]
        index = case != "Raw"
        tail = index and case != "Head"
        for x in INPUTS:
            frame = next(pending)
            require(frame.row[0] == "SumCases::" + name, name + " execution order")
            missing = case in ("Past", "Before", "Large") if index else not 0 <= x < 3
            n, m = check_collection(frame, default, index, tail, missing, array)
            tails += tail
            counts += n
            items += m
            errors += missing and not default
    require(next(pending, None) is None, "extra element lookup")
    return dict(entries=len(frames), tail_lookups=tails, counts=counts, items=items, bounds=errors)


def check(out, fx, hosts):
    dll, names = prepare(out)
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {k: v for k, v in reference.items() if k not in PROBES}
    result, paths = hosts_run(out / "loaded", hosts, dll, dependencies(fx), data)
    verify_host(result, data)
    print("PASS element lookups", len(data) * len(INPUTS), validate(data, *map(read_rows, paths), digest(dll)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ("runtime", "hosts", "out"):
        parser.add_argument("--" + argument, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
