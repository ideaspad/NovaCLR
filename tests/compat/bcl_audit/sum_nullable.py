"""Compare nullable integer Sum overloads with Windows x64 .NET 10.0.14 using SDK 10.0.403."""
import argparse
from collections import Counter
import json
from pathlib import Path

from external_cases import build
from migration import require
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, NAME, SDK, dependencies, hosts_run, read_rows, verify_host
from linked_events import LinkedEvent, LinkedFrame, parse_events


def source():
    methods = {}
    for prefix, scalar in (("Int", "int"), ("Long", "long")):
        q = scalar + "?"
        convert = "x" if scalar == "int" else "((long)x << 32) + 19"
        digest_result = "value" if scalar == "int" else "(int)(value >> 32) ^ (int)value"
        def result(body):
            return f"""{q} answer = {body};
        {scalar} value = answer.GetValueOrDefault();
        return answer.HasValue ? {digest_result} : 917;"""
        for path in ("Select", "Direct"):
            def call(selector):
                if path == "Select":
                    return f"a.Select({selector}).Sum()"
                return f"a.Sum({selector})"
            assign = f"Func<int, {q}> map = "
            name = prefix + path
            start = """var a = new int[4];
        a[0] = 0;
        a[1] = 1;
        a[2] = 2;
        a[3] = 3;
        """
            methods[name + "Mixed"] = start + assign + f"v => v == 1 ? {convert} : v == 3 ? 37 : null;\n        " + f"""
        try {{ {result(call("map"))} }}
        catch (OverflowException e) {{ return e.HResult; }}"""
            methods[name + "AllNull"] = start + assign + "v => null;\n        " + result(call("map"))
            methods[name + "Empty"] = ("var a = new int[0];\n        " + assign +
                                       "v => throw new ArgumentException();\n        " + result(call("map")))
            overflow = f"v => v == 0 ? {scalar}.MaxValue : v == 2 ? (x > 0 ? 1 : -1) : null;\n        "
            methods[name + "Overflow"] = start + assign + overflow + f"""
        try {{ {result(call("map"))} }}
        catch (OverflowException e) {{ return e.HResult; }}"""
            methods[name + "Fault"] = start + assign + f"""v =>
        {{
            if (v == 2) throw new ArgumentException();
            GC.Collect();
            return v == 1 ? {convert} : null;
        }};
        try {{ {result(call("map"))} }}
        catch (ArgumentException e) {{ return e.HResult; }}"""
            methods[name + "Nested"] = start + assign + f"""v =>
        {{
            if (v != 1) return null;
            var inner = new int[2];
            inner[1] = 9;
            Func<int, {q}> child = w => w == 0 ? null : w + (x & 255);
            return {"inner.Sum(child)" if path == "Direct" else "inner.Select(child).Sum()"};
        }};
        """ + result(call("map"))
        methods[prefix + "Array"] = f"""var a = new {q}[3];
        a[1] = {convert};
        """ + result("a.Sum()")
        methods[prefix + "ArrayEmpty"] = result(f"new {q}[0].Sum()")
        methods[prefix + "ArrayAllNull"] = result(f"new {q}[5].Sum()")
        methods[prefix + "ArrayCopy"] = f"""var a = new {q}[4];
        var alias = a;
        alias[2] = {convert};
        a[a.Length - 1] = alias[2];
        a[2] = alias[1];
        GC.Collect();
        """ + result("a.Sum()")
        methods[prefix + "ArrayOverflow"] = f"""var a = new {q}[4];
        a[0] = {scalar}.MinValue;
        a[2] = x < 0 ? -1 : 1;
        a[3] = 17;
        try {{ {result("a.Sum()")} }}
        catch (OverflowException e) {{ return e.HResult; }}"""
        methods[prefix + "ArrayBounds"] = f"""var a = new {q}[2];
        try {{ a[x] = 12; }}
        catch (IndexOutOfRangeException e) {{ return e.HResult; }}
        """ + result("a.Sum()")
        methods[prefix + "ArrayNegative"] = f"""try {{
            var a = new {q}[x < 0 ? -1 : 1];
            {result("a.Sum()")}
        }} catch (OverflowException e) {{ return e.HResult; }}"""
        missing = f"Enumerable.Sum((System.Collections.Generic.IEnumerable<{q}>)null)"
        methods[prefix + "SourceNull"] = f"""try {{ {result(missing)} }}
        catch (ArgumentNullException e) {{ return e.ParamName == "source" ? 3 : 4; }}"""
        methods[prefix + "MapNull"] = f"""try {{ {result('new int[0].Sum((Func<int, ' + q + '>)null)')} }}
        catch (ArgumentNullException e) {{ return e.ParamName == "selector" ? 5 : 6; }}"""
        methods[prefix + "BothNull"] = f"""try {{ {result('Enumerable.Sum((int[])null, (Func<int, ' + q + '>)null)')} }}
        catch (ArgumentNullException e) {{ return e.ParamName == "source" ? 7 : 8; }}"""
    code, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    return code, names


def prepare(out, fx):
    out.mkdir(parents=True)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}),
                                     encoding="utf-8")
    code, names = source()
    dll = build(out / "caller", "SumNullable", code,
                "<OutputType>Exe</OutputType><LangVersion>14</LangVersion></PropertyGroup>")
    data = oracle(out, "default", dll, names, fx / "System.Linq.dll")
    return dll, {n: data[n] for n in names if n not in PROBES}


# Public entry, generic IL helper and call operand in Microsoft .NET 10.0.14.
PUBLIC = {
    (False, False): ("06000115", "2B0000D9"),
    (False, True): ("06000116", "2B0000DA"),
    (True, False): ("06000121", "2B0000E5"),
    (True, True): ("06000122", "2B0000E6"),
}
SITES = {
    # IL offsets and operands in Sum<TSource,TAccumulator> and Sum<TSource,TResult,TAccumulator>.
    "zero": ("000A", "0A0000F5", "0014", "0A000165", "060016AE", "06001740"),
    "open": ("0017", "0A000063", "0021", "0A000043", "0600A411"),
    "move": ("004F", "0A000026", "0064", "0A000026", "0600A147"),
    "current": ("0020", "0A000064", "002A", "0A000044", "0600A412"),
    "invoke": (None, None, "0032", "0A00006C", "06001322"),
    "has": ("0028", "0A000065", "003B", "0A00006D", "06001AD2"),
    "get": ("0032", "0A000066", "0044", "0A00006E", "06001AD4"),
    "convert": ("0037", "2B000013", "004C", "2B000011", "060016B0", "06001742"),
    "add": ("0042", "0A00005F", "0057", "0A000069", "0600167F", "06001711"),
    "dispose": ("005C", "0A000027", "0071", "0A000027", "060015A4"),
    "truncate": ("0063", "2B0000DE", "0078", "2B0000E4", "060016B2", "06001744"),
    "ctor": ("006E", "0A000164", "0083", "0A000167", "06001AD1"),
}
NULLS = {"SourceNull": "0005", "BothNull": "0005", "MapNull": "000F"}
NATIVE = ("1002F", "00000058")
SELECT = ("1002F", "00000057")


EQUALITY = (CORE, "06000989", "System.String::op_Equality")
SELECT_NAME = "System.Linq.Enumerable::Select"
SELECT_ROOT = (LINQ, "060000F1", SELECT_NAME)
SELECT_SLOTS = {
    "open": ("0017", "0A000063", "060001CD"),
    "current": ("0020", "0A000064", "060001CA"),
    "dispose": ("005C", "0A000027", "060001CC"),
    "next": ("004F", "0A000026", "060002BA"),
    "fault": ("004F", "0A000026", "060002BA"),
    "end": ("004F", "0A000026", "060002BA"),
}


def check_call(frame, site, operand, target, method, outcome="return"):
    require(isinstance(frame, LinkedFrame) and frame.outcome == outcome and
            frame.row[3:7] == ("IL_" + site, operand, target, method), "incorrect method " + method)
    return frame.children


def check_service(item, site, operand, method):
    require(isinstance(item, LinkedEvent) and item.event == "service" and
            item.row[3:7] == ("IL_" + site, operand, CORE, method), "incorrect service " + method)


def validate_constructor(frame, small, clone=False):
    if clone:
        site, operand = "000C", "0A000339" if small else "0A00031A"
    else:
        site, operand = ("006F", "0A000133") if small else ("008F", "0A000135")
    base, = check_call(frame, site, operand, LINQ, "060002E5" if small else "060002B7")
    thread, obj = check_call(base, "000F" if small else "0001", "0A00030B", LINQ, "060001DE")
    check_service(thread, "0001", "0A000254", "06000548")
    require(not check_call(obj, "000C", "0A00025E", CORE, "060006ED"), "object constructor")


def validate_select(frame, dll, counts, small=False):
    require(frame.row[1] == dll and frame.row[4].startswith("2B") and frame.row[5:] == SELECT_ROOT and
            frame.outcome == "return" and len(frame.children) == 2, "invalid Select entry")
    flag, result = frame.children
    initializers = check_call(flag, "0066", "0600005D", LINQ, "0600005D")
    require(len(initializers) == int(counts["select"] == 0), "wrong switch initialization")
    for initializer in initializers:
        lookup, = check_call(initializer, "0000", "0400000B", LINQ, "0600014E")
        check_service(lookup, "0007", "0A000001", "06000C0E")
        counts["switch_init"] += 1
    counts["select"] += 1
    if frame.row[0].endswith("Empty"):
        empty = check_call(result, "0086", "2B0000B4", CORE, "060002BC")
        key = "empty_int" if "::Int" in frame.row[0] else "empty_long"
        require(len(empty) == int(not counts[key]), "wrong empty array initialization")
        for initializer in empty:
            require(not check_call(initializer, "0000", "0A00006D", CORE, "060002F9"), "empty initializer")
        counts[key] += 1
    else:
        validate_constructor(result, small)
        counts["size_iterator" if small else "array_iterator"] += 1


def validate_iterator(frame, step, dll, name, counts):
    il, operand, method = SELECT_SLOTS[step]
    children = check_call(frame, il, operand, LINQ, method, "unwind" if step == "fault" else "return")
    if step == "open":
        thread, = children
        check_service(thread, "000E", "0A000254", "06000548")
    elif step in ("next", "fault"):
        invoke, enter, exit_event = children
        check_service(invoke, "0032", "0A000298", "06001322")
        exit_kind = "callback-unwind" if step == "fault" else "callback-return"
        require(isinstance(enter, LinkedEvent) and enter.event == "callback" and
                enter.row[5] == dll and "<" + name + ">" in enter.row[7] and
                exit_event == LinkedEvent(enter.row, exit_kind), name + " iterator callback")
        counts["callback"] += 1
        counts[exit_kind] += 1
    elif step == "end":
        dispose, = children
        require(not check_call(dispose, "003F", "0A000310", LINQ, "060001CC"), "end cleanup")
    else:
        require(not children, name + " unexpected iterator work")


def expected(data):
    for name in data:
        for x in INPUTS:
            if name.endswith("ArrayBounds") and x not in (0, 1):
                continue
            if name.endswith("ArrayNegative") and x < 0:
                continue
            # parse_events yields the reentrant call when it closes, before its outer call.
            if name.endswith("Nested"):
                yield name, x, True
            yield name, x, False


def path(name, x, child):
    case = name.removeprefix("Long").removeprefix("Int")
    if case in NULLS:
        return ("null",), "unwind"
    direct = case.startswith("Direct")
    array = case.startswith("Array")
    kind = case.removeprefix("Select").removeprefix("Direct")
    count, present = {
        "Mixed": (4, {1, 3}), "AllNull": (4, set()), "Empty": (0, set()), "Overflow": (4, {0, 2}),
        "Fault": (4, {1}), "Nested": (2 if child else 4, {1}), "Array": (3, {1}),
        "ArrayEmpty": (0, set()), "ArrayAllNull": (5, set()), "ArrayCopy": (4, {3}),
        "ArrayOverflow": (4, {0, 2, 3}), "ArrayBounds": (2, {x}), "ArrayNegative": (1, set()),
    }[kind]
    overflow = ((kind == "Mixed" and name.startswith("Int") and x == 2147483647) or
                (kind == "Overflow" and x > 0) or (kind == "ArrayOverflow" and x < 0))
    result = ["zero", "open"]
    for index in range(count):
        if not direct and not array:
            if kind == "Fault" and index == 2:
                return result + ["fault", "dispose"], "unwind"
            result += ["next", "current"]
        else:
            result.append("move")
            result.append("current")
        if direct:
            result += ["invoke", "callback"]
            if kind == "Fault" and index == 2:
                return result + ["callback-unwind", "dispose"], "unwind"
            result.append("callback-return")
        result.append("has")
        if index in present:
            result += ["get", "convert"]
            if overflow and index == (3 if kind == "Mixed" else 2):
                return result + ["overflow", "dispose"], "unwind"
            result.append("add")
    last = "end" if count and not direct and not array else "move"
    return result + [last, "dispose", "truncate", "ctor"], "return"


def validate_frame(frame, name, x, child, dll, counts):
    case = name.removeprefix("Long").removeprefix("Int")
    wide = name.startswith("Long")
    direct = case.startswith("Direct") or case in ("MapNull", "BothNull")
    public, spec = PUBLIC[direct, wide]
    helper = "06000126" if direct else "0600011A"
    steps, outcome = path(name, x, child)
    require(frame.row[0:2] == ("SumCases::" + name, dll) and frame.row[5:] == (LINQ, public, NAME) and
            frame.row[4].startswith("2B" if direct else "0A") and frame.outcome == outcome, name + " entry")
    require(len(frame.children) == 1 and isinstance(frame.children[0], LinkedFrame), name + " wrong helper")
    inner = frame.children[0]
    site = "IL_0002" if direct else "IL_0001"
    require(inner.row[1:] == (LINQ, public, site, spec, LINQ, helper, NAME) and inner.outcome == outcome and
            len(inner.children) == len(steps), name + " helper path")
    counts[public] += 1
    counts[outcome] += 1
    for step, event in zip(steps, inner.children, strict=True):
        counts[step] += 1
        row = event.row
        require(row[1:3] == (LINQ, helper), name + " wrong frame")
        if case.startswith("Select") and case != "SelectEmpty" and step in SELECT_SLOTS:
            validate_iterator(event, step, dll, name, counts)
            continue
        if step == "null":
            require(isinstance(event, LinkedFrame) and event.outcome == "unwind" and
                    row[3:7] == ("IL_" + NULLS[case], "06000555", LINQ, "06000555") and
                    [(r.row[2], r.row[3]) for r in event.events() if r.event == "throw"] ==
                    [("06000555", "IL_000B")], name + " null check")
            continue
        key = ("invoke" if direct else "move") if step.startswith("callback") else step
        if key == "overflow":
            key = "add"
        sites = SITES[key]
        index = 2 if direct else 0
        require(row[3:5] == ("IL_" + sites[index], sites[index + 1]), name + " " + step + " site")
        if step.startswith("callback"):
            require(isinstance(event, LinkedEvent) and event.event == step and row[5] == dll and
                    ("<" + name + ">") in row[7], name + " callback")
            continue
        token = sites[5 if wide and len(sites) == 6 else 4]
        require(row[5:7] == (CORE, token), name + " " + step + " target")
        if key in ("open", "move", "current", "dispose", "invoke"):
            require(isinstance(event, LinkedEvent) and event.event == "service", name + " " + key)
        elif step == "overflow":
            require(isinstance(event, LinkedFrame) and event.outcome == "unwind" and
                    [(r.row[2], r.row[3]) for r in event.events() if r.event == "throw"] ==
                    [(token, "IL_0002")], name + " checked addition")
        else:
            require(isinstance(event, LinkedFrame) and event.outcome == "return", name + " " + key)
            if key in ("has", "get", "ctor"):
                require(not event.children and row[7].startswith("System.Nullable`1::"), name + " nullable")


def check_dispatch(dispatch, managed, roots, dll, overloads):
    members = {f.row[4] for f in roots}
    require(len(members) == overloads and all(r[2:4] not in (NATIVE, SELECT) for r in dispatch),
            "native or missing overload")
    calls = [(r[4], r[5], r[1], r[3]) for r in dispatch if r[2] == "28" and r[3] in members]
    entries = [(r[0], r[2], r[3], r[4]) for r in managed if r[1] == dll and r[-1] == "enter"]
    require(entries == calls and len(calls) == len(roots), "unmatched caller site")
    exits = [(r[4], r[5], r[1], r[3], r[2]) for r in dispatch
             if r[0] in (NAME, SELECT_NAME, EQUALITY[2]) and r[2] in ("20000", "20001")]
    require(exits == [(f.row[0], f.row[2], f.row[3], f.row[6], "20000" if f.outcome == "return" else "20001")
                      for f in roots], "unmatched dispatch exit")


def validate(data, dispatch, managed, dll):
    roots = list(parse_events(managed))
    require(all(isinstance(f, LinkedFrame) for f in roots), "legacy root")
    expected_frames = list(expected(data))
    sums = [f for f in roots if f.row[7] == NAME]
    selections = [f for f in roots if f.row[5:] == SELECT_ROOT]
    # Each ParamName check is a linked String equality after the failed Sum.
    # Keep it in the dispatch join and verify the caller and the Equals body.
    sites = {"IntSourceNull": "002D", "IntMapNull": "0033", "IntBothNull": "002E",
             "LongSourceNull": "0034", "LongMapNull": "003A", "LongBothNull": "0035"}
    comparisons = [(i, f) for i, f in enumerate(roots) if f.row[5:] == EQUALITY]
    callers = [name for name in data if name in sites for _ in INPUTS]
    require(len(sums) == len(expected_frames) and len(comparisons) == len(callers) and
            len(sums) + len(selections) + len(comparisons) == len(roots), "wrong nullable invocation count")
    for (i, frame), name in zip(comparisons, callers, strict=True):
        require(i > 0 and frame.row[:2] == ("SumCases::" + name, dll) and
                roots[i - 1].row[:3] == frame.row[:3] and roots[i - 1].row[7] == NAME and
                roots[i - 1].outcome == "unwind", name + " ParamName caller")
        equals, = check_call(frame, sites[name], "0A000019", CORE, EQUALITY[1])
        check_call(equals, "0002", "06000987", CORE, "06000987")
    counts = Counter()
    for frame in selections:
        validate_select(frame, dll, counts)
    for frame, (name, x, child) in zip(sums, expected_frames, strict=True):
        validate_frame(frame, name, x, child, dll, counts)
    check_dispatch(dispatch, managed, roots, dll, 6 + int(bool(comparisons)))
    require([f.row[0] for f in selections] ==
            ["SumCases::" + n for n, _, _ in expected_frames if "Select" in n], "wrong projection order")
    listeners = []
    for row in managed:
        if row[-1] == "callback":
            listeners.append(row)
        elif row[-1] in ("callback-return", "callback-unwind"):
            require(listeners.pop()[:-1] == row[:-1], "callback mismatch")
        elif row[1] == dll and row[-1] == "enter" and listeners:
            require(len(listeners) == 1 and row[0].endswith("Nested") and
                    row[1:3] == listeners[-1][5:7], "wrong reentrant caller")
            counts["reentry" if row[7] == NAME else "select_reentry"] += 1
    require(not listeners and counts["reentry"] == sum(child for _, _, child in expected_frames), "reentry")
    require(counts["select_reentry"] == sum(child and "Select" in name for name, _, child in expected_frames),
            "wrong nested projection count")
    return counts


def run_cases(out, fx, hosts):
    images = dependencies(fx)
    dll, data = prepare(out, fx)
    compare(out, hosts, images, dll, data)


def compare(out, hosts, images, dll, data):
    loaded, traces = hosts_run(out / "loaded", hosts, dll, images, data)
    verify_host(loaded, data)
    ops, events = map(read_rows, traces)
    counts = validate(data, ops, events, digest(dll))
    subset = {name: data[name] for name in ("IntSelectNested", "IntDirectFault", "IntArray",
                                             "LongDirectNested", "LongSelectMixed", "LongArray")}
    fallback, traces = hosts_run(out / "missing", hosts, dll,
                                [i for i in images if i.name != "System.Linq.dll"], subset)
    verify_host(fallback, subset, ("IntArray", "LongArray"))
    legacy, events = map(read_rows, traces)
    total = sum("Array" not in name for name, _, _ in expected(subset))
    require(not events and sum(r[2:4] == NATIVE for r in legacy) == total, "missing LINQ route")
    denied = {name: data[name] for name in ("IntArray", "LongDirectEmpty")}
    missing, traces = hosts_run(out / "missing-core", hosts, dll,
                               [i for i in images if i.name != "System.Private.CoreLib.dll"], denied)
    verify_host(missing, denied, denied, 5)
    require(not read_rows(traces[1]) and all(r[2:4] != NATIVE for r in read_rows(traces[0])),
            "incomplete dependencies entered Sum")
    files = [dll, *images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    summary = {"rows": len(data) * len(INPUTS), "loaded": counts, "legacy_calls": total,
               "sha256": {str(p): digest(p) for p in files}}
    (out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print(f"PASS {summary['rows']} nullable rows, {total} legacy calls")
    print(json.dumps(counts))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    options = parser.parse_args()
    run_cases(options.out.resolve(), options.runtime.resolve(), options.hosts.resolve())


if __name__ == "__main__":
    main()
