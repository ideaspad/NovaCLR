"""Verify the fused Int32 Where.Select iterator through the First wrappers."""
import argparse
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))

from first_where import check_callbacks, terminal_frames
from first_select import check_calls
from element_at_index import child
from linked_events import LinkedEvent, LinkedFrame, parse_events
from list_endpoint_values import check_error
from migration import require
from single_predicate import prepare as compile_cases
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, dependencies, hosts_run, read_rows, verify_host


def source():
    methods = {}
    for kind, invoke in (("First", "q.First()"), ("Default", "q.FirstOrDefault()"),
                         ("Explicit", "q.FirstOrDefault(~x)")):
        for shape in ("Array", "List"):
            cases = ["Head", "Hit", "Miss", "Empty", "Write", "Current",
                     "PredicateRetry", "SelectorRetry", "BothRetry", "Twice"]
            if shape == "List":
                cases += ["Grow", "Clear"]
            for case in cases:
                setup = "new int[]" if shape == "Array" else "new List<int>(3)"
                values = "" if case == "Empty" else "7, x, 17"
                mutate = {"Write": "a[1] = 41;", "Grow": "a.Add(1); a[1] = 41;", "Clear": "a.Clear();"}.get(case)
                action = f"if (tests == 1) {{ {mutate} GC.Collect(); }}" if mutate else ""
                if case == "Current":
                    action = "if (tests == 2) { a[1] = 41; GC.Collect(); }"
                pred_fault = map_fault = ""
                if case in ("PredicateRetry", "BothRetry"):
                    pred_fault = "if (tests == 2) throw new FormatException();"
                if case in ("SelectorRetry", "BothRetry"):
                    map_fault = "if (maps == 1) throw new OverflowException();"
                condition = {"Miss": "false", "Head": "true"}.get(case, "tests % 2 == 0")
                result = f"int result = {invoke};"
                if case in ("Miss", "Empty") and kind == "First":
                    result = f"""int result;
        try {{ {invoke}; return -71; }}
        catch (InvalidOperationException e) {{ result = e.Message.Length; }}"""
                if case == "BothRetry":
                    result = f"""int result;
        try {{ {invoke}; return -74; }}
        catch (OverflowException) {{ GC.Collect(); result = x; }}"""
                if case.endswith("Retry"):
                    error = "FormatException" if pred_fault else "OverflowException"
                    result = f"""try {{ {invoke}; return -72; }}
        catch ({error}) {{ GC.Collect(); }}
        {result}"""
                if case == "Twice":
                    result += f"\n        a[1] = ~x;\n        result = unchecked(3 * result + {invoke});"
                methods[kind + shape + case] = f"""var a = {setup} {{ {values} }};
        int tests = 0, maps = 0, trace = 0;
        var q = a.Where(n => {{
            if (++tests > 4) throw new InvalidOperationException();
            trace = trace * 10 + 1;
            {action}{pred_fault}
            return {condition};
        }}).Select(n => {{
            ++maps;
            trace = trace * 10 + 2;
            {map_fault}
            GC.Collect();
            return unchecked(n * 7 + 9);
        }});
        if (trace != 0) return -73;
        {result}
        return unchecked(result + trace * 37 + tests * 101 + maps * 1001);"""
    code, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    return "using System.Collections.Generic;\n" + code, names


def prepare(out):
    return compile_cases(out, source, "FirstWhereSelect")


def check_sources(data, managed):
    sources = iter(f for f in parse_events(managed) if isinstance(f, LinkedFrame) and f.row[5] == LINQ and
                   f.row[6] in ("06000145", "060000F1"))
    for name in data:
        listed = "List" in name
        for _ in INPUTS:
            where, select = next(sources), next(sources)
            for body in (where, select):
                require(body.row[0] == "SumCases::" + name and body.outcome == "return" and
                        not any(e.event.startswith("callback") for e in body.events()), name + " eager query")
            if name.endswith("ArrayEmpty"):
                check_calls(where, [("IL_0026", "0600005D", LINQ, "0600005D"),
                                    ("IL_004D", "2B000035", CORE, "060002BC")])
                check_calls(select, [("IL_0066", "0600005D", LINQ, "0600005D"),
                                     ("IL_0086", "2B0000B4", CORE, "060002BC")])
                continue
            create = ("IL_0067", "0A000196", LINQ, "06000382") if listed else (
                "IL_0055", "0A000195", LINQ, "06000373")
            check_calls(where, [("IL_0026", "0600005D", LINQ, "0600005D"), create])
            target = "06000385" if listed else "06000376"
            _, override = check_calls(select, [("IL_001E", "0600005D", LINQ, "0600005D"),
                                               ("IL_0056", "2B0000B3", LINQ, target)])
            ctor = ("0A000392", "060003A0") if listed else ("0A00038A", "0600038E")
            check_calls(override, [("IL_000D", ctor[0], LINQ, ctor[1])])
    require(next(sources, None) is None, "extra source")


def service(body, index, site, operand, method):
    call = body.children[index]
    require(isinstance(call, LinkedEvent) and call.event == "service" and
            call.row[3:7] == (site, operand, CORE, method), body.row[0] + " span service")


def check_fusion(body, listed, fault):
    if listed:
        borrow, convert, loop = check_calls(body, [("IL_0006", "2B000008", CORE, "06007CAC"),
                                                  ("IL_000B", "0A000031", CORE, "06001E89"),
                                                  ("IL_001D", "0A00039A", LINQ, "06000399")],
                                            2 if fault else None)
        ctor, = check_calls(convert, [("IL_000D", "0A000819", CORE, "06001CD8")])
        require(not borrow.children and not ctor.children, body.row[0] + " list conversion")
    else:
        convert, loop = check_calls(body, [("IL_0006", "0A000032", CORE, "06001CDF"),
                                           ("IL_0018", "0A00039A", LINQ, "06000399")],
                                    1 if fault else None)
        ctor, = check_calls(convert, [("IL_0001", "0A000820", CORE, "06001CD4")])
        require(len(ctor.children) == 1, body.row[0] + " array conversion")
        service(ctor, 0, "IL_000D", "2B00032C", "06007BA9")
    require(len(body.children) == (3 if listed else 2) and len(convert.children) == 1,
            body.row[0] + " extra conversion")
    return loop


def check_loop(loop, name, reads, miss, fault, predicate_fault, dll):
    sites = []
    pos = 0
    for _ in range(reads):
        size = child(loop, pos, "IL_002F", "0A00001A", CORE, "06001CDA")
        item = child(loop, pos + 1, "IL_0009", "0A000320", CORE, "06001CD9")
        require(not size.children and len(item.children) == 1, name + " span access")
        service(item, 0, "IL_0016", "2B0004B3", "06008364")
        service(loop, pos + 2, "IL_0016", "0A00027F", "06001322")
        sites.append(("IL_0016", 0))
        pos += 5  # Length, Item, Invoke, callback and return/unwind.
    if miss:
        size = child(loop, pos, "IL_002F", "0A00001A", CORE, "06001CDA")
        require(not size.children, name + " final span length")
        pos += 1
    elif not predicate_fault:
        service(loop, pos, "IL_0022", "0A000298", "06001322")
        sites.append(("IL_0022", 1))
        pos += 3
    require(len(loop.children) == pos, name + " short circuit")
    check_callbacks(loop, name, dll, sites, fault)
    return len(sites)


def validate(data, dispatch, managed, dll):
    require(not any(r[2] == "1002F" for r in dispatch), "legacy LINQ")
    frames = terminal_frames(data, dispatch, managed, dll, lambda _: ["06000145", "060000F1"])
    check_sources(data, managed)
    pending = iter(frames)
    arrays = lists = empty = reads = callbacks = faults = 0
    for name in data:
        miss = name.endswith(("Miss", "Empty"))
        failure = miss and name.startswith("First")
        count = 0 if name.endswith("Empty") else 3 if miss else 1 if name.endswith("Head") else 2
        for _ in INPUTS:
            for attempt in range(2 if name.endswith(("Twice", "Retry")) else 1):
                fault = name.endswith("BothRetry") or (name.endswith("Retry") and not attempt)
                predicate_fault = not attempt and name.endswith(("PredicateRetry", "BothRetry"))
                frame = next(pending)
                require(frame.outcome == ("unwind" if fault or failure else "return") and
                        len(frame.children) == 1 + failure, name + " wrapper")
                if failure:
                    check_error(frame.children[-1], False, name)
                helper = child(frame, 0, "IL_0003", "2B000045", LINQ, "0600006F", fault)
                require(len(helper.children) == 2, name + " TryGetFirst")
                child(helper, 0, "IL_000A", "0600005D", LINQ, "0600005D")
                if name.endswith("ArrayEmpty"):
                    body = child(helper, 1, "IL_001D", "2B000047", LINQ, "06000070")
                    check_calls(body, [("IL_000B", "0A000048", CORE, "06000311")])
                    check_callbacks(body, name, dll, [], False)
                    empty += 1
                    continue
                listed = "List" in name
                token = "060003A8" if listed else "06000398"
                body = child(helper, 1, "IL_0025", "0A00004A", LINQ, token, fault)
                loop = check_fusion(body, listed, fault)
                callbacks += check_loop(loop, name, count, miss, fault, predicate_fault, dll)
                arrays += not listed
                lists += listed
                reads += count
                faults += fault
    require(next(pending, None) is None, "extra First")
    return dict(entries=len(frames), arrays=arrays, lists=lists, empty=empty,
                reads=reads, callbacks=callbacks, faults=faults)


def check(out, fx, hosts):
    dll, names = prepare(out)
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {k: v for k, v in reference.items() if k not in PROBES}
    images = dependencies(fx)
    result, paths = hosts_run(out / "loaded", hosts, dll, images, data)
    verify_host(result, data)
    print("PASS Where.Select First", len(data) * len(INPUTS), validate(data, *map(read_rows, paths), digest(dll)))
    partial = [p for p in images if p.name != "System.Runtime.InteropServices.dll"]
    sample = {k: data[k] for k in ("FirstArrayHit", "DefaultArrayMiss", "ExplicitListHit")}
    result, paths = hosts_run(out / "no-interop", hosts, dll, partial, sample)
    verify_host(result, sample, {"ExplicitListHit"}, 5, "missing filter span dependency")
    require(not any(r[2] == "1002F" for r in read_rows(paths[0])), "legacy LINQ on missing list dependency")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("runtime", "hosts", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
