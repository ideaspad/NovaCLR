"""Exercise First after Where on arrays, lists and checked upstream iterators."""
import argparse
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))

from element_at_index import child
from first_values import ROOTS
from linked_events import LinkedEvent, LinkedFrame, parse_events
from list_endpoint_values import check_error
from migration import require
from single_predicate import prepare as compile_cases
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, dependencies, hosts_run, read_rows, verify_host


def source():
    methods = {}
    for kind in ROOTS:
        member = "First" if kind == "First" else "FirstOrDefault"
        call = f"q.{member}({'~x' if kind == 'Explicit' else ''})"
        for shape, setup in (("Array", "var a = new int[] { 7, x, 17 };"),
                             ("List", "var a = new List<int>(3) { 7, x, 17 };"),
                             ("Nested", "var a = new int[] { 7, x, 17 };")):
            base = "a.Select(n => { ++reads; return n; })" if shape == "Nested" else "a"
            for case, predicate in (
                ("Hit", "if (++calls > 2) throw new FormatException(); GC.Collect(); return calls == 2;"),
                ("Miss", "++calls; return false;"),
                ("Empty", "throw new FormatException();"),
                ("Retry", "if (++calls == 2) throw new FormatException(); return calls == 4;"),
                ("Twice", "return ++calls % 2 == 0;"),
            ):
                init = setup if case != "Empty" else ("var a = new List<int>();" if shape == "List"
                                                      else "var a = new int[0];")
                body = f"int result = {call};"
                if case in ("Miss", "Empty") and kind == "First":
                    body = f"""int result;
        try {{ {call}; return -150; }}
        catch (InvalidOperationException e) {{ result = e.Message.Length; }}"""
                if case == "Retry":
                    body = f"""try {{ {call}; return -190; }}
        catch (FormatException) {{ }}
        {body}"""
                if case == "Twice":
                    body += f"\n        a[1] = ~x;\n        result = unchecked(result * 3 + {call});"
                methods[kind + shape + case] = f"""{init}
        int calls = 0, reads = 0;
        var q = {base}.Where(n => {{ {predicate} }});
        {body}
        return unchecked(result + calls * 100 + reads * 1000);"""
        for case, action in (("Write", "a[1] = 41;"), ("Grow", "a.Add(91); a[1] = 41;"),
                             ("Clear", "a.Clear();")):
            methods[kind + "List" + case] = f"""var a = new List<int>(3) {{ 7, x, 17 }};
        int calls = 0;
        var q = a.Where(n => {{
            if (++calls == 1) {{ {action} GC.Collect(); }}
            return calls == 2;
        }});
        int result = {call};
        return unchecked(result + calls * 100);"""
        methods[kind + "Combined"] = f"""var a = new int[] {{ 7, x, 17 }};
        int tests = 0, matches = 0;
        var q = a.Where(n => ++tests != 1).Where(n => ++matches == 1);
        int result = {call};
        return unchecked(result + tests * 100 + matches * 1000);"""
        methods[kind + "Small"] = f"""AppContext.SetSwitch("System.Linq.Enumerable.IsSizeOptimized", true);
        var a = new int[] {{ 7, x, 17 }};
        int calls = 0;
        var q = a.Where(n => ++calls == 2);
        int result = {call};
        return unchecked(result + calls * 100);"""
    text, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    return "using System.Collections.Generic;\n" + text, names


def prepare(out):
    return compile_cases(out, source, "FirstWhere")


def where_methods(name):
    methods = ["060000F1"] if "Nested" in name else []
    return methods + ["06000145"] * (2 if name.endswith("Combined") else 1)


def terminal_frames(data, dispatch, managed, dll, source_methods=where_methods):
    require(not any(r[2] == "1002F" and r[3] in ("00000001", "00000007") for r in dispatch),
            "legacy First terminal")
    roots = [f for f in parse_events(managed) if isinstance(f, LinkedFrame) and f.row[5] == LINQ]
    expected = []
    for name in data:
        token = ROOTS[next(k for k in ROOTS if name.startswith(k))]
        calls = source_methods(name) + [token] * (2 if name.endswith(("Twice", "Retry")) else 1)
        expected.extend([("SumCases::" + name, method) for method in calls] * len(INPUTS))
    require([(f.row[0], f.row[6]) for f in roots] == expected, "deferred source or terminal order")
    frames = [f for f in roots if f.row[6] in ROOTS.values()]
    members = {f.row[4]: f.row[6] for f in frames}
    require(len(members) == 3 and set(members.values()) == set(ROOTS.values()) and
            all(f.row[1] == dll and f.row[4].startswith("2B") and members[f.row[4]] == f.row[6] for f in frames),
            "First MethodSpec identity")
    calls = [(r[4], r[5], r[1], r[3]) for r in dispatch if r[2] == "28" and r[3] in members]
    require(calls == [(f.row[0], f.row[2], f.row[3], f.row[4]) for f in frames], "First entry")
    exits = [(r[4], r[5], r[1], r[3], r[2]) for r in dispatch if r[0].startswith("System.Linq.Enumerable::First")
             and r[2] in ("20000", "20001")]
    require(exits == [(f.row[0], f.row[2], f.row[3], f.row[6], "20000" if f.outcome == "return" else "20001")
                      for f in frames], "First exit")
    return frames


def check_list(body, calls, exhausted):
    name = body.row[0]
    children = [c for c in body.children if isinstance(c, LinkedFrame)]
    span = ("IL_000D", "2B000008", CORE, "06007CAC")
    length = ("IL_003A", "0A000015", CORE, "06001E7A")
    item = ("IL_001A", "0A000016", CORE, "06001E79")
    expected = [span] + [length, item] * calls + [length] * exhausted
    require([c.row[3:7] for c in children] == expected and all(c.outcome == "return" for c in children),
            name + " list span order")
    for c in children:
        if c.row[6] == item[-1]:
            require(len(c.children) == 1 and isinstance(c.children[0], LinkedEvent) and
                    c.children[0].event == "service" and
                    c.children[0].row[3:7] == ("IL_0016", "2B0004B3", CORE, "06008364"), name + " span item")
        else:
            require(not c.children, name + " unexpected span child")


def check_nested(body, calls, exhausted):
    name = body.row[0]
    opened = ("IL_000D", "0A000024", LINQ, "060001CD")
    move = ("IL_002D", "0A000026", LINQ, "060002BA")
    current = ("IL_0016", "0A000025", LINQ, "060001CA")
    dispose = ("IL_003A", "0A000027", LINQ, "060001CC")
    expected = [opened] + [move, current] * calls + [move] * exhausted + [dispose]
    children = [c for c in body.children if isinstance(c, LinkedFrame)]
    require([c.row[3:7] for c in children] == expected and all(c.outcome == "return" for c in children) and
            children[-1] is body.children[-1], name + " upstream cleanup")


def check_callbacks(body, name, dll, sites, fault):
    events = [e for e in body.events() if e.event.startswith("callback")]
    require(len(events) == 2 * len(sites), name + " callback count")
    for i, (site, index) in enumerate(sites):
        start, stop = events[2 * i:2 * i + 2]
        outcome = "callback-unwind" if fault and i == len(sites) - 1 else "callback-return"
        require(start.event == "callback" and start.row[1] == LINQ and start.row[3] == site and
                start.row[5] == dll and start.row[7].endswith(f"::<{name}>b__{index}") and
                stop.row == start.row and stop.event == outcome, name + " callback site or unwind")


def validate(data, dispatch, managed, dll):
    frames = terminal_frames(data, dispatch, managed, dll)
    pending = iter(frames)
    arrays = lists = nested = empty = small = callbacks = faults = 0
    for name in data:
        miss = name.endswith(("Miss", "Empty"))
        failure = miss and name.startswith("First")
        calls = 0 if name.endswith("Empty") else 3 if miss else 2
        for _ in INPUTS:
            for attempt in range(2 if name.endswith(("Retry", "Twice")) else 1):
                fault = name.endswith("Retry") and not attempt
                frame = next(pending)
                require(frame.outcome == ("unwind" if fault or failure else "return") and
                        len(frame.children) == 1 + failure, name + " wrapper")
                helper = child(frame, 0, "IL_0003", "2B000045", LINQ, "0600006F", fault)
                require(len(helper.children) == 2, name + " unexpected helper work")
                child(helper, 0, "IL_000A", "0600005D", LINQ, "0600005D")
                if failure:
                    check_error(frame.children[-1], False, name)
                if name.endswith(("NestedEmpty", "ArrayEmpty", "Small")):
                    body = child(helper, 1, "IL_001D", "2B000047", LINQ, "06000070")
                    if name.endswith("Small"):
                        require(len(body.children) == 4, name + " compact iterator")
                        for i, (site, operand, method) in enumerate((
                                ("001F", "0A000043", "060001CD"), ("0026", "0A000026", "060003B9"),
                                ("0031", "0A000044", "060001CA"), ("003F", "0A000027", "060001CC"))):
                            child(body, i, "IL_" + site, operand, LINQ, method)
                        sites = [("IL_003E", 0)] * 2
                        small += 1
                    else:
                        require(len(body.children) == 1, name + " empty traversal")
                        child(body, 0, "IL_000B", "0A000048", CORE, "06000311")
                        sites = []
                        empty += 1
                elif "List" in name:
                    body = child(helper, 1, "IL_0025", "0A00004A", LINQ, "0600038A", fault)
                    check_list(body, calls, miss)
                    sites = [("IL_0027", 0)] * calls
                    lists += 1
                elif "Nested" in name:
                    body = child(helper, 1, "IL_0025", "0A00004A", LINQ, "0600036F", fault)
                    check_nested(body, calls, miss)
                    sites = [("IL_0032", 0), ("IL_001E", 1)] * calls
                    nested += 1
                else:
                    body = child(helper, 1, "IL_0025", "0A00004A", LINQ, "0600037E", fault)
                    sites = [("IL_001C", 0)] * calls
                    if name.endswith("Combined"):
                        sites = [("IL_0007", 0), ("IL_0007", 0), ("IL_0015", 1)]
                        require([c.row[6] for c in body.children if isinstance(c, LinkedFrame)] ==
                                ["06000563", "06000563"], name + " combined predicates")
                    arrays += 1
                check_callbacks(body, name, dll, sites, fault)
                callbacks += len(sites)
                faults += int(fault)
    require(next(pending, None) is None, "extra First call")
    return dict(entries=len(frames), arrays=arrays, lists=lists, nested=nested, empty=empty,
                small=small, callbacks=callbacks, faults=faults)


def check(out, fx, hosts):
    dll, names = prepare(out)
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    images = dependencies(fx)
    for small in (False, True):
        # The size switch is read once by the Enumerable initializer.
        data = {k: v for k, v in reference.items() if k not in PROBES and k.endswith("Small") == small}
        result, paths = hosts_run(out / ("small" if small else "loaded"), hosts, dll, images, data)
        verify_host(result, data)
        stats = validate(data, *map(read_rows, paths), digest(dll))
        print("PASS First after Where", len(data) * len(INPUTS), stats)
    # An unregistered interop facade cannot resolve a list span. Arrays
    # remain independent and the list must not execute a legacy terminal.
    sample = {k: reference[k] for k in ("FirstArrayHit", "DefaultArrayMiss", "ExplicitListHit")}
    partial = [p for p in images if p.name != "System.Runtime.InteropServices.dll"]
    rejected, paths = hosts_run(out / "no-interop", hosts, dll, partial, sample)
    verify_host(rejected, sample, {"ExplicitListHit"}, 5, "missing filter span dependency")
    require(not any(r[2] == "1002F" and r[3] in ("00000001", "00000007") for r in read_rows(paths[0])),
            "legacy terminal on missing list dependency")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("runtime", "hosts", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
