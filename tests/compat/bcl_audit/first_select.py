"""Check the actual TryGetFirst virtual target after Select on Int32 sources."""
import argparse
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))

from element_at_index import child
from first_values import ROOTS
from first_where import check_callbacks, terminal_frames
from linked_events import LinkedFrame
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
        success = f"int result = {call};"
        empty = success if kind != "First" else f"""int result;
        try {{ {call}; return -801; }}
        catch (InvalidOperationException e) {{ result = e.Message.Length; }}"""
        retry = f"""try {{ {call}; return -802; }}
        catch (FormatException) {{ }}
        {success}"""
        for shape, item in (("Array", "int[]"), ("List", "List<int>")):
            scenarios = ["Hit", "Empty", "Twice", "Retry", "Combined", "Small"]
            if shape == "List":
                scenarios += ["Cleared", "Added"]
            for case in scenarios:
                init = "new " + item + (" { }" if case in ("Empty", "Added") else " { 4, 11, 31 }")
                set_switch = "" if case != "Small" else (
                    'AppContext.SetSwitch("System.Linq.Enumerable.IsSizeOptimized", true);\n        ')
                action = {
                    "Added": "a.Add(x);", "Cleared": "a.Clear();", "Empty": "",
                }.get(case, "a[0] = x;")
                test = "if (++calls != 1) throw new FormatException();"
                if case == "Retry":
                    test = "if (++calls == 1) throw new FormatException();"
                elif case == "Twice":
                    test = "++calls;"
                extra = ".Select(n => { ++outer; return ~n; })" if case == "Combined" else ""
                body = empty if case in ("Empty", "Cleared") else retry if case == "Retry" else success
                if case == "Twice":
                    body += f"\n        a[0] = ~x;\n        result = unchecked(3 * result + {call});"
                methods[kind + shape + case] = f"""{set_switch}var a = {init};
        int calls = 0, outer = 0;
        var q = a.Select(n => {{ {test} GC.Collect(); return unchecked(n + 17); }}){extra};
        if (calls != 0 || outer != 0) return -803;
        {action}
        {body}
        return unchecked(result + calls * 101 + outer * 1000);"""
        for case in ("Hit", "Miss", "SelectorRetry", "PredicateRetry", "UpstreamRetry"):
            def fail(stage):
                if case == stage + "Retry":
                    return "if (++faults == 1) throw new FormatException(); "
                return ""

            match = "false" if case == "Miss" else "n == 12"
            body = empty if case == "Miss" else retry if case.endswith("Retry") else success
            methods[kind + "Nested" + case] = f"""var a = new int[] {{ 4, 11, 31 }};
        int reads = 0, tests = 0, maps = 0, faults = 0;
        var q = a.Select(n => {{ ++reads; {fail('Upstream')}return n + 1; }})
            .Where(n => {{ ++tests; {fail('Predicate')}return {match}; }})
            .Select(n => {{ ++maps; {fail('Selector')}GC.Collect(); return unchecked(n + x); }});
        if (reads != 0 || tests != 0 || maps != 0) return -804;
        {body}
        return unchecked(result + reads * 100 + tests * 1000 + maps * 10000 + faults);"""
    text, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    return "using System.Collections.Generic;\n" + text, names


def prepare(out):
    return compile_cases(out, source, "FirstSelect")


def select_methods(name):
    if "Nested" in name:
        return ["060000F1", "06000145", "060000F1"]
    return ["060000F1"] * (2 if name.endswith("Combined") else 1)


def check_calls(body, expected, unwound=None):
    calls = [c for c in body.children if isinstance(c, LinkedFrame)]
    require([c.row[3:7] for c in calls] == expected and
            all(c.outcome == ("unwind" if i == unwound else "return") for i, c in enumerate(calls)),
            body.row[0] + " call order or unwind")
    return calls


def nested_sites(body, name, attempt, fault):
    opened = ("IL_000D", "0A000024", LINQ, "060001CD")
    move = ("IL_0038", "0A000026", LINQ, "060002BA")
    current = ("IL_0016", "0A000025", LINQ, "060001CA")
    dispose = ("IL_0045", "0A000027", LINQ, "060001CC")
    upstream = fault and "Upstream" in name
    condition = fault and "Predicate" in name
    miss = name.endswith("Miss")
    reads = 0 if upstream else 1 if condition else 3 if miss else 2
    expected = [opened] + [move, current] * reads + [move] * (miss or upstream) + [dispose]
    calls = check_calls(body, expected, 1 if upstream else None)
    require(calls[-1] is body.children[-1], name + " finally order")
    check_calls(calls[0], [("IL_0016", "0A000255", LINQ, "060002B9")] * attempt)
    if miss:
        # MoveNext closes its cursor on exhaustion before the outer finally.
        check_calls(calls[-2], [("IL_003F", "0A000310", LINQ, "060001CC")])
    sites = [("IL_0032", 0), ("IL_001E", 1)] * reads
    if upstream:
        sites.append(("IL_0032", 0))
    elif not condition and not miss:
        sites.append(("IL_002F", 2))
    return sites


def validate(data, dispatch, managed, dll):
    frames = terminal_frames(data, dispatch, managed, dll, select_methods)
    pending = iter(frames)
    arrays = lists = nested = empty = small = callbacks = faults = clones = 0
    for name in data:
        miss = name.endswith(("Empty", "Cleared", "Miss"))
        failure = miss and name.startswith("First")
        for _ in INPUTS:
            for attempt in range(2 if name.endswith(("Twice", "Retry")) else 1):
                fault = name.endswith("Retry") and not attempt
                frame = next(pending)
                require(frame.outcome == ("unwind" if fault or failure else "return") and
                        len(frame.children) == 1 + failure, name + " wrapper")
                if failure:
                    check_error(frame.children[-1], False, name)
                helper = child(frame, 0, "IL_0003", "2B000045", LINQ, "0600006F", fault)
                require(len(helper.children) == 2, name + " helper")
                child(helper, 0, "IL_000A", "0600005D", LINQ, "0600005D")
                if name.endswith(("ArrayEmpty", "Small")):
                    body = child(helper, 1, "IL_001D", "2B000047", LINQ, "06000070")
                    if name.endswith("Small"):
                        check_calls(body, [("IL_001F", "0A000043", LINQ, "060001CD"),
                                           ("IL_0026", "0A000026", LINQ, "060002E9"),
                                           ("IL_0031", "0A000044", LINQ, "060001CA"),
                                           ("IL_003F", "0A000027", LINQ, "060001CC")])
                        sites = [("IL_0048", 0)]
                        small += 1
                    else:
                        check_calls(body, [("IL_000B", "0A000048", CORE, "06000311")])
                        sites = []
                        empty += 1
                elif "Nested" in name:
                    body = child(helper, 1, "IL_0025", "0A00004A", LINQ, "060003B3", fault)
                    sites = nested_sites(body, name, attempt, fault)
                    nested += 1
                    clones += attempt
                else:
                    is_list = "List" in name
                    token = "060002D2" if is_list else "060002C3"
                    body = child(helper, 1, "IL_0025", "0A00004A", LINQ, token, fault)
                    expected = []
                    site = "IL_0022" if is_list else "IL_0015"
                    if is_list:
                        expected.append(("IL_0006", "0A0001E7", CORE, "0600A445"))
                        if not miss:
                            expected.append(("IL_001D", "0A0002F6", CORE, "0600A44B"))
                        lists += 1
                    else:
                        arrays += 1
                    sites = [] if miss else [(site, 0)]
                    if name.endswith("Combined"):
                        expected.append((site, "0A000298", LINQ, "06000565"))
                        sites = [("IL_000D", 0), ("IL_0012", 1)]
                    check_calls(body, expected)
                check_callbacks(body, name, dll, sites, fault)
                callbacks += len(sites)
                faults += int(fault)
    require(next(pending, None) is None, "extra projected First")
    return dict(entries=len(frames), arrays=arrays, lists=lists, nested=nested, empty=empty,
                small=small, callbacks=callbacks, faults=faults, clones=clones)


def check(out, fx, hosts):
    dll, names = prepare(out)
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    images = dependencies(fx)
    for small in (False, True):
        data = {k: v for k, v in reference.items() if k not in PROBES and k.endswith("Small") == small}
        result, paths = hosts_run(out / ("small" if small else "loaded"), hosts, dll, images, data)
        verify_host(result, data)
        stats = validate(data, *map(read_rows, paths), digest(dll))
        print("PASS First after Select", len(data) * len(INPUTS), stats)
    # ListSelect uses Count/Item, so even a missing CollectionsMarshal
    # facade must not force it back onto a legacy terminal.
    sample = {k: reference[k] for k in ("FirstListHit", "DefaultListEmpty", "ExplicitListAdded")}
    partial = [p for p in images if p.name != "System.Runtime.InteropServices.dll"]
    result, paths = hosts_run(out / "no-interop", hosts, dll, partial, sample)
    verify_host(result, sample)
    validate(sample, *map(read_rows, paths), digest(dll))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("runtime", "hosts", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
