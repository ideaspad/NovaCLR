"""Audit Last and LastOrDefault on concrete, fused and nested Int32 projections."""
import argparse
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))

from element_at_index import child
from first_select import check_calls
from first_where import check_callbacks
from first_where_select import service
from linked_events import LinkedFrame, parse_events
from list_endpoint_values import check_error
from list_endpoints import terminal_frames
from migration import require
from single_predicate import prepare as compile_cases
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, dependencies, hosts_run, read_rows, verify_host


ROOTS = {"Last": "06000089", "Default": "0600008B", "Explicit": "0600008C"}


SWITCH = 'AppContext.SetSwitch("System.Linq.Enumerable.IsSizeOptimized", true);'


def source(small=False):
    methods = {}
    for kind, call in (("Last", "q.Last()"), ("Default", "q.LastOrDefault()"),
                       ("Explicit", "q.LastOrDefault(~x)")):
        for shape in ("Array", "List"):
            for op in ("Filter", "Map", "Fused", "Nested", "NestedMap"):
                if small and op not in ("Filter", "Map"):
                    continue
                nested = op.startswith("Nested")
                select = op in ("Map", "Fused", "NestedMap")
                cases = ["Hit", "Empty", "Twice"]
                if op != "Map":
                    cases += ["Miss", "PredicateRetry"]
                if select:
                    cases += ["SelectorRetry"]
                if nested:
                    cases += ["UpstreamRetry"]
                elif not small and op != "Map":
                    cases += ["Tail", "Write", "Current"]
                    if shape == "List":
                        cases += ["Grow", "Clear"]
                for case in cases:
                    setup = "new int[]" if shape == "Array" else "new List<int>(3)"
                    values = "" if case == "Empty" else "7, x, 17"
                    target = "a"
                    if nested:
                        fail = "if (reads == 1) throw new DivideByZeroException();" if case == "UpstreamRetry" else ""
                        target += f""".Select(n => {{
            trace = unchecked(trace * 31 + n);
            ++reads;
            {fail}
            return unchecked(n + 1);
        }})"""
                    if op != "Map":
                        pred = "tests % 3 != 0" if nested else "tests % 2 == 0"
                        pred = {"Miss": "false", "Tail": "true"}.get(case, pred)
                        step = 2 if case == "Current" else 1
                        edit = {"Write": "a[1] = 41;", "Current": "a[1] = 41;",
                                "Grow": "a.Add(33); a[1] = 41;", "Clear": "a.Clear();"}.get(case)
                        action = f"if (tests == {step}) {{ {edit} GC.Collect(); }}" if edit else ""
                        if case == "PredicateRetry":
                            action = f"if (tests == {3 if nested else 2}) throw new FormatException();"
                        if case == "Tail":
                            action = "if (tests > 1) throw new FormatException();"
                        target += f""".Where(n => {{
            trace = unchecked(trace * 31 + n + 1);
            ++tests;
            {action}
            return {pred};
        }})"""
                    if select:
                        fail = "if (maps == 1) throw new OverflowException();" if case == "SelectorRetry" else ""
                        target += f""".Select(n => {{
            trace = unchecked(trace * 31 + n + 2);
            ++maps;
            {fail}
            GC.Collect();
            return unchecked(n * 7 + x);
        }})"""
                    result = f"int result = {call};"
                    if kind == "Last" and case in ("Empty", "Miss"):
                        result = f"""int result;
        try {{ {call}; return -91; }}
        catch (InvalidOperationException e) {{ result = e.Message.Length; }}"""
                    if case.endswith("Retry"):
                        error = {"PredicateRetry": "FormatException", "SelectorRetry": "OverflowException",
                                 "UpstreamRetry": "DivideByZeroException"}[case]
                        result = f"""try {{ {call}; return -92; }}
        catch ({error}) {{ GC.Collect(); }}
        {result}"""
                    if case == "Twice":
                        result += f"\n        a[{2 if op == 'Map' else 1}] = ~x;\n        "
                        result += f"result = unchecked(result * 3 + {call});"
                    before = SWITCH + "\n        " if small else ""
                    methods[kind + shape + op + case] = f"""{before}var a = {setup} {{ {values} }};
        int reads = 0, tests = 0, maps = 0, trace = 0;
        var q = {target};
        if ((reads | tests | maps) != 0) return -93;
        {result}
        return unchecked(result + reads * 101 + tests * 37 + maps * 17 + trace);"""
    code, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    if small:
        marker = "        Console.Error.WriteLine"
        code = code.replace(marker, "        " + SWITCH + "\n" + marker)
    return "using System.Collections.Generic;\n" + code, names


def prepare(out, small=False):
    return compile_cases(out, lambda: source(small), "LastProjected" + ("Small" if small else ""))


def operator(name):
    return next(op for op in ("NestedMap", "Nested", "Fused", "Map", "Filter") if op in name)


def attempts(name):
    return 2 if name.endswith(("Retry", "Twice")) else 1


def check_entries(data, managed, dll):
    roots = iter(f for f in parse_events(managed) if isinstance(f, LinkedFrame) and f.row[5] == LINQ)
    where, select = "06000145", "060000F1"
    methods = {"Filter": [where], "Map": [select], "Fused": [where, select],
               "Nested": [select, where], "NestedMap": [select, where, select]}
    for name in data:
        token = ROOTS[next(k for k in ROOTS if name.startswith(k))]
        for _ in INPUTS:
            for expected in methods[operator(name)] + [token] * attempts(name):
                frame = next(roots)
                require(frame.row[:2] == ("SumCases::" + name, dll) and frame.row[4].startswith("2B") and
                        frame.row[6] == expected, name + " unexpected root")
                if expected != token:
                    require(frame.outcome == "return" and not any(e.event.startswith("callback")
                            for e in frame.events()), name + " eager evaluation")
    require(next(roots, None) is None, "unexpected query")


def span_item(body, pos, site):
    item = child(body, pos, site, "0A000320", CORE, "06001CD9")
    require(len(item.children) == 1, body.row[0] + " span item")
    service(item, 0, "IL_0016", "2B0004B3", "06008364")


def reverse_sites(body, name, count, hit, fault):
    listed = "List" in name
    fused = "Fused" in name
    if not listed and not fused:
        check_calls(body, [])
        return [("IL_001E", 0)] * count
    if listed:
        child(body, 0, "IL_0006", "2B000008", CORE, "06007CAC")
        convert = child(body, 1, "IL_000B", "0A000031", CORE, "06001E89")
        check_calls(convert, [("IL_000D", "0A000819", CORE, "06001CD8")])
        pos = 2
    else:
        convert = child(body, 0, "IL_0006", "0A000032", CORE, "06001CDF")
        ctor, = check_calls(convert, [("IL_0001", "0A000820", CORE, "06001CD4")])
        service(ctor, 0, "IL_000D", "2B00032C", "06007BA9")
        pos = 1
    if fused:
        require(len(body.children) == pos + 1, name + " extra fusion")
        body = child(body, pos, "IL_001D" if listed else "IL_0018", "0A00039B", LINQ, "0600039B", fault)
        pos = 0
    child(body, pos, "IL_0002" if fused else "IL_001A", "0A00001A", CORE, "06001CDA")
    pos += 1
    site = "IL_001A" if fused else "IL_0032"
    sites = [(site, 0)] * count
    for _ in range(count):
        span_item(body, pos, "IL_0010" if fused else "IL_0028")
        service(body, pos + 1, site, "0A00027F", "06001322")
        pos += 4
    if hit:
        # These reverse paths reload the element after the predicate.
        span_item(body, pos, "IL_0028" if fused else "IL_003F")
        pos += 1
        if fused:
            service(body, pos, "IL_0032", "0A000298", "06001322")
            sites.append(("IL_0032", 1))
            pos += 3
    require(len(body.children) == pos, name + " extra span reads")
    return sites


def nested_sites(body, name, attempt, fault, miss):
    listed = "List" in name
    projected = "NestedMap" in name
    upstream = fault and "Upstream" in name
    predicate = fault and "Predicate" in name
    move = "060002C9" if listed else "060002BA"
    expected = [("IL_0006", "0A000024", LINQ, "060001CD"), ("IL_000D", "0A000026", LINQ, move)]
    sites = []
    transform = ("IL_0048" if listed else "IL_0032", 0)
    if upstream:
        sites.append(transform)
    elif not name.endswith("Empty"):
        for i in range(3):
            # Before the first match the loop searches. Afterwards the
            # second loop updates its candidate through exhaustion.
            search = not i or miss
            expected.append(("IL_0024" if search else "IL_003B", "0A000025", LINQ, "060001CA"))
            sites += [transform, ("IL_002C" if search else "IL_0043", 1)]
            if i < 2 or not predicate:
                site = ("IL_0065" if projected else "IL_005A") if miss else "IL_004D"
                expected.append((site, "0A000026", LINQ, move))
        if projected and not predicate and not miss:
            sites.append(("IL_005B", 2))
    expected.append(("IL_0081" if projected else "IL_0076", "0A000027", LINQ, "060001CC"))
    calls = check_calls(body, expected, 1 if upstream else None)
    require(calls[-1] is body.children[-1], name + " finally order")
    clone = "060002C8" if listed else "060002B9"
    check_calls(calls[0], [("IL_0016", "0A000255", LINQ, clone)] * attempt)
    if not upstream and not predicate:
        dispose = calls[-2].children[-1]
        require(isinstance(dispose, LinkedFrame) and dispose.outcome == "return" and
                dispose.row[3:7] == ("IL_0055" if listed else "IL_003F", "0A000310", LINQ, "060001CC"),
                name + " upstream exhaustion")
    return sites


def compact_sites(helper, name, attempt, fault, miss):
    base = child(helper, 0, "IL_001E", "0A0000D3", LINQ, "060001DC", fault)
    require(len(base.children) == 1, name + " inherited forwarder")
    body = child(base, 0, "IL_0002", "2B000120", LINQ, "06000090", fault)
    mapped = "Map" in name
    move = "060002E9" if mapped else "060003B9"
    clone = "060002EC" if mapped else "060003B8"
    count = 0 if name.endswith("Empty") else (1 if mapped else 2) if fault else 3
    yielded = 0 if miss or fault else 3 if mapped else 2 if attempt and name.endswith("Twice") else 1
    expected = [("IL_0023", "0A000043", LINQ, "060001CD"), ("IL_002A", "0A000026", LINQ, move)]
    expected += [("IL_0032", "0A000044", LINQ, "060001CA"), ("IL_0039", "0A000026", LINQ, move)] * yielded
    expected.append(("IL_004E", "0A000027", LINQ, "060001CC"))
    calls = check_calls(body, expected, 1 if fault else None)
    require(calls[-1] is body.children[-1], name + " compact finally")
    check_calls(calls[0], [("IL_0016", "0A000255", LINQ, clone)] * attempt)
    if not fault:
        dispose = ("IL_0055", "0A000310") if mapped else ("IL_005C", "0A0001C4")
        check_calls(calls[-2], [(*dispose, LINQ, "060001CC")])
    return body, [("IL_0048" if mapped else "IL_003E", 0)] * count


def validate(data, dispatch, managed, dll, small=False):
    require(not any(r[2] == "1002F" for r in dispatch), "legacy LINQ terminal")
    frames = terminal_frames(dispatch, managed, ROOTS)
    check_entries(data, managed, dll)
    pending = iter(frames)
    callbacks = faults = empty = filters = maps = fused = nested = clones = 0
    for name in data:
        op = operator(name)
        listed = "List" in name
        miss = name.endswith(("Empty", "Miss"))
        failure = miss and name.startswith("Last")
        count = 0 if name.endswith("Empty") else 3 if miss else 1 if name.endswith("Tail") else 2
        targets = {"Filter": ("0600037F", "0600038B"), "Map": ("060002C4", "060002D3"),
                   "Fused": ("0600039A", "060003A9"), "Nested": ("06000370",) * 2,
                   "NestedMap": ("060003B4",) * 2}
        for _ in INPUTS:
            for attempt in range(attempts(name)):
                fault = name.endswith("Retry") and not attempt
                frame = next(pending)
                require(frame.outcome == ("unwind" if fault or failure else "return") and
                        len(frame.children) == 1 + failure, name + " wrapper")
                if failure:
                    check_error(frame.children[-1], False, name)
                helper = child(frame, 0, "IL_0003", "2B00005B", LINQ, "0600008F", fault)
                require(len(helper.children) == 1, name + " TryGetLast")
                if small:
                    body, sites = compact_sites(helper, name, attempt, fault, miss)
                    check_callbacks(body, name, dll, sites, fault)
                    maps += op == "Map"
                    filters += op == "Filter"
                    callbacks += len(sites)
                    clones += attempt
                    faults += fault
                    continue
                if not listed and name.endswith("Empty"):
                    body = child(helper, 0, "IL_0016", "2B00005D", LINQ, "06000090")
                    check_calls(body, [("IL_000B", "0A000048", CORE, "06000311")])
                    check_callbacks(body, name, dll, [], False)
                    empty += 1
                    continue
                body = child(helper, 0, "IL_001E", "0A0000D3", LINQ, targets[op][listed], fault)
                if op == "Map":
                    expected = []
                    if listed:
                        expected.append(("IL_0006", "0A0001E7", CORE, "0600A445"))
                        if not miss:
                            expected.append(("IL_0021", "0A0002F6", CORE, "0600A44B"))
                    check_calls(body, expected)
                    sites = [] if miss else [("IL_0026" if listed else "IL_0019", 0)]
                    maps += 1
                elif op.startswith("Nested"):
                    sites = nested_sites(body, name, attempt, fault, miss)
                    nested += 1
                    clones += attempt
                else:
                    hit = not miss and not (fault and "Predicate" in name)
                    sites = reverse_sites(body, name, count, hit, fault)
                    filters += op == "Filter"
                    fused += op == "Fused"
                check_callbacks(body, name, dll, sites, fault)
                callbacks += len(sites)
                faults += fault
    require(next(pending, None) is None, "extra Last")
    return dict(entries=len(frames), filters=filters, maps=maps, fused=fused, empty=empty,
                nested=nested, clones=clones, callbacks=callbacks, faults=faults)


def run_cases(out, fx, hosts, small):
    dll, names = prepare(out, small)
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {k: v for k, v in reference.items() if k not in PROBES}
    images = dependencies(fx)
    result, paths = hosts_run(out / "loaded", hosts, dll, images, data)
    verify_host(result, data)
    stats = validate(data, *map(read_rows, paths), digest(dll), small)
    print("PASS projected Last", out.name, len(data) * len(INPUTS), stats)
    if small:
        return
    partial = [p for p in images if p.name != "System.Runtime.InteropServices.dll"]
    sample = {k: data[k] for k in ("LastArrayFusedHit", "ExplicitListMapHit", "DefaultListFilterHit",
                                   "ExplicitListFusedHit")}
    rejected, paths = hosts_run(out / "no-interop", hosts, dll, partial, sample)
    verify_host(rejected, sample, {"DefaultListFilterHit", "ExplicitListFusedHit"}, 5, "missing filter span dependency")
    require(not any(r[2] == "1002F" for r in read_rows(paths[0])), "legacy LINQ on missing interop")


def check(out, fx, hosts):
    run_cases(out / "default", fx, hosts, False)
    run_cases(out / "small", fx, hosts, True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("runtime", "hosts", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
