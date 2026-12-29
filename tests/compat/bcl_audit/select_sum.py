"""Check deferred Select<int, int> and Select<int, long> in dual NovaCLR hosts."""
import argparse
from collections import Counter
import json
from pathlib import Path

from external_cases import build
from migration import require
from sum_cases import INPUTS, PROBES, caller, digest, run
from sum_int64 import CORE, LINQ, SDK, dependencies, hosts_run, read_rows, verify_host
from linked_events import LinkedEvent, LinkedFrame, parse_events
from select_cases import check_move
from sum_nullable import (NAME, SELECT_ROOT, check_call, check_dispatch, check_service, validate_constructor,
                          validate_select)


def source():
    methods = {}
    switch = 'AppContext.SetSwitch("System.Linq.Enumerable.IsSizeOptimized", true);'
    for stem, scalar in (("Int", "int"), ("Long", "long")):
        mapping = f"Func<int, {scalar}>"
        wide = scalar == "long"
        value = "((long)item << 34) + (x & 255)" if wide else "item + (x & 255)"
        def fold(name):
            return f"((int)({name} >> 32) ^ (int){name})" if wide else name
        start = """var a = new int[3];
        a[0] = 1; a[1] = 2; a[2] = 3;
        int calls = 0;
        """
        capture = start + f"""{mapping} map = item =>
        {{
            ++calls;
            GC.Collect();
            return {value};
        }};
        var query = a.Select(map);
        if (calls != 0) return -101;
        a[2] = 6;
        var first = query.Sum();
        a[0] = 5;
        """
        finish = f"""var second = query.Sum();
        return (calls << 19) ^ ({fold("first")} << 10) ^ {fold("second")};"""
        methods[stem + "Repeat"] = capture + finish
        methods[stem + "Optimized"] = (switch + "\n        " + capture + switch.replace("true", "false") +
                                        "\n        " + finish)
        methods[stem + "Retry"] = start + f"""{mapping} map = item =>
        {{
            if (++calls == 2) throw new ArgumentException();
            return {value};
        }};
        var query = a.Select(map);
        try {{ query.Sum(); return -102; }}
        catch (ArgumentException) {{ a[2] = 9; }}
        var result = query.Sum();
        return (calls << 16) ^ {fold("result")};"""
        methods[stem + "Empty"] = f"""{mapping} map = item => throw new ArgumentException();
        var result = new int[0].Select(map).Sum();
        return {fold("result")};"""
        methods[stem + "Nested"] = start + f"""{mapping} map = item =>
        {{
            ++calls;
            var b = new int[2];
            b[0] = item;
            b[1] = x & 7;
            {mapping} step = n => n + 2;
            return b.Select(step).Sum();
        }};
        var result = a.Select(map).Sum();
        return (calls << 16) ^ {fold("result")};"""
        for sign, bound, step in (("Positive", "MaxValue", "1"), ("Negative", "MinValue", "-1")):
            methods[stem + "Overflow" + sign] = start + f"""{mapping} map = item =>
        {{
            ++calls;
            if (item == 3) throw new InvalidOperationException();
            return item == 1 ? {scalar}.{bound} : {step};
        }};
        try {{ a.Select(map).Sum(); return -105; }}
        catch (OverflowException) {{ return calls; }}"""
        for suffix, seq, selector, argument in (
                ("NullSource", "((int[])null)", "map", "source"),
                ("NullSelector", "new int[0]", f"({mapping})null", "selector"),
                ("BothNull", "((int[])null)", f"({mapping})null", "source")):
            pre = f"{mapping} map = item => item;\n        " if selector == "map" else ""
            methods[stem + suffix] = pre + f"""try {{ {seq}.Select({selector}); return -103; }}
        catch (ArgumentNullException e) {{ return e.ParamName == "{argument}" ? 12 : -104; }}"""
    program, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    # The reference process must set the switch before Main's first Enumerable call.
    program = program.replace("public static void Main()\n    {", """public static void Main(string[] args)
    {
        if (args.Length == 1) """ + switch + """
        Console.WriteLine(new int[1].Select(v => v).GetType().Name);""")
    return program, names


def prepare(out):
    out.mkdir(parents=True)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}),
                                     encoding="utf-8")
    code, _ = source()
    return build(out / "caller", "SelectSum", code,
                 "<OutputType>Exe</OutputType><LangVersion>14</LangVersion></PropertyGroup>")


def reference(out, fx, dll, small):
    _, names = source()
    label = "optimized" if small else "ordinary"
    args = ["dotnet", "exec", "--fx-version", "10.0.14", dll]
    process = run(out, label, [*args, "optimized"] if small else args)
    require(process.returncode == 0 and Path(process.stderr.decode().strip()).samefile(fx / "System.Linq.dll"),
            "unexpected reference image")
    lines = process.stdout.decode().splitlines()
    require(lines[0] == ("SizeOptIListSelectIterator`2" if small else "ArraySelectIterator`2"), "iterator profile")
    rows = [line.split("\t") for line in lines[1:]]
    require([row[1] for row in rows] == names and all(row[0] == "SumCases" and len(row) == 7 for row in rows),
            "wrong reference rows")
    return {row[1]: list(map(int, row[2:])) for row in rows
            if row[1] not in PROBES and row[1].endswith("Optimized") == small}


def check_consumer(frame, name, dll, small, mode, counts):
    wide = name.startswith("Long")
    overflow = "Overflow" in name
    fault = mode == "first" and name.endswith("Retry")
    outcome = "unwind" if fault or overflow else "return"
    require(frame.row[:2] == ("SumCases::" + name, dll) and frame.outcome == outcome and
            frame.row[5:] == (LINQ, "0600010E" if wide else "0600010D", NAME), "wrong Sum entry")
    helper, = frame.children
    children = check_call(helper, "0001", "2B0000CF" if wide else "2B0000CE", LINQ, "06000112", outcome)
    probe, *items = children
    services = check_call(probe, "000D", "2B000009", LINQ, "06000062")
    sites = [("0003", "0A0000A7", "060006EB"), ("000D", "0A000003", "06000A81"),
             ("0012", "0A0000A8", "06000B35")]
    if name.endswith("Empty"):
        sites += [("001B", "2B000040", "06008361"), ("0020", "0A0000AA", "06001CDF")]
    else:
        sites += [("002D", "0A0000A7", "060006EB"), ("0037", "0A000003", "06000A81"),
                  ("003C", "0A0000A8", "06000B35")]
    for event, site in zip(services, sites, strict=True):
        check_service(event, *site)
    counts[outcome] += 1
    if name.endswith("Empty"):
        span, = items
        *guards, zero, length = check_call(span, "0015", "2B000010", LINQ, "06000113")
        check_call(zero, "00A9", "0A0000F5", CORE, "06001740" if wide else "060016AE")
        check_service(length, "00E9", "0A000042", "06001CDA")
        require(all(isinstance(e, LinkedEvent) and e.event == "service" and e.row[5] == CORE and
                    e.row[3] < "IL_00A9" for e in guards), "unexpected empty span work")
        counts["span"] += 1
        return
    zero, acquire, *body = items
    check_call(zero, "001B", "0A0000F5", CORE, "06001740" if wide else "060016AE")
    actions = check_call(acquire, "0028", "0A000043", LINQ, "060001CD")
    if mode == "second":
        clone, = actions
        ctor, = check_call(clone, "0016", "0A000255", LINQ, "060002EC" if small else "060002B9")
        validate_constructor(ctor, small, True)
        counts["clone"] += 1
    else:
        thread, = actions
        check_service(thread, "000E", "0A000254", "06000548")
    count = 2 if overflow or fault or mode == "inner" else 3
    for i in range(count):
        move, *body = body
        fails = fault and i == 1
        check_move(move, "fault" if fails else "next", name, dll, small, not i, counts, "0051")
        if fails:
            counts["listener_fault"] += 1
            break
        current, convert, add, *body = body
        require(not check_call(current, "0031", "0A000044", LINQ, "060001CA"), "iterator Current")
        check_call(convert, "0039", "2B000013", CORE, "06001742" if wide else "060016B0")
        fails = overflow and i == 1
        check_call(add, "0044", "0A00005F", CORE, "06001711" if wide else "0600167F",
                   "unwind" if fails else "return")
        if fails:
            require([e.row[3] for e in add.events() if e.event == "throw"] == ["IL_0002"], "addition overflow")
            counts["overflow"] += 1
        counts["current"] += 1
    if not (fault or overflow):
        end, *body = body
        check_move(end, "end", name, dll, small, False, counts, "0051")
    dispose, = body
    require(not check_call(dispose, "005E", "0A000027", LINQ, "060001CC"), "missing Sum cleanup")
    counts["finally_dispose"] += 1


def validate(data, dispatch, managed, dll, small):
    roots = list(parse_events(managed))
    require(all(isinstance(f, LinkedFrame) for f in roots), "legacy managed root")
    check_dispatch(dispatch, managed, roots, dll, 4)
    require(all(r[2] != "1002F" for r in dispatch), "native enumerable operation")
    counts = Counter()
    pending = iter(roots)
    for name in data:
        for _ in INPUTS:
            selection = next(pending)
            require(selection.row[:2] == ("SumCases::" + name, dll) and selection.row[5:] == SELECT_ROOT and
                    selection.row[4].startswith("2B"), "wrong projection entry")
            if "Null" in name:
                require(selection.outcome == "unwind", "accepted null argument")
                site = "000F" if name.endswith("NullSelector") else "0005"
                fail, = selection.children
                _, ctor, event = check_call(fail, site, "06000555", LINQ, "06000555", "unwind")
                check_service(ctor, "0006", "0A000657", "06000C95")
                require(isinstance(event, LinkedEvent) and event.event == "throw" and
                        event.row[3] == "IL_000B", "expected null argument throw")
                counts["selector_null" if site == "000F" else "source_null"] += 1
                continue
            validate_select(selection, dll, counts, small)
            if name.endswith("Nested"):
                for _ in range(3):
                    inner = next(pending)
                    validate_select(inner, dll, counts, small)
                    require(inner.row[0] == selection.row[0] and inner.row[2] != selection.row[2], "nested producer")
                    result = next(pending)
                    require(inner.row[2] == result.row[2], "nested consumer")
                    check_consumer(result, name, dll, small, "inner", counts)
                    counts["nested"] += 1
            result = next(pending)
            require(result.row[2] == selection.row[2], "consumer caller mismatch")
            check_consumer(result, name, dll, small, "first", counts)
            if name.endswith(("Repeat", "Retry", "Optimized")):
                result = next(pending)
                require(result.row[2] == selection.row[2], "repeated consumer caller mismatch")
                check_consumer(result, name, dll, small, "second", counts)
    require(next(pending, None) is None, "unexpected trailing call")
    counts["select_entries"] = counts["select"] + counts["source_null"] + counts["selector_null"]
    counts["sum_entries"] = counts["return"] + counts["unwind"]
    return counts


def dependencies_missing(out, hosts, dll, images, data):
    subset = {k: data[k] for k in ("IntRepeat", "IntEmpty", "IntRetry", "LongRepeat", "LongEmpty", "LongRetry")}
    absent, paths = hosts_run(out / "no-linq", hosts, dll,
                              [i for i in images if i.name != "System.Linq.dll"], subset)
    denied = [name for name in subset if name.startswith("Long")]
    verify_host(absent, subset, denied, 5, "wide projection requires a linked producer")
    routes, managed = map(read_rows, paths)
    legacy = Counter(row[3] for row in routes if row[2] == "1002F")
    require(not managed and legacy == {"00000030": 15, "00000006": 25}, "unexpected legacy route")
    absent, paths = hosts_run(out / "no-core", hosts, dll,
                              [i for i in images if i.name != "System.Private.CoreLib.dll"], subset)
    verify_host(absent, subset, subset, 5)
    require(not any(map(read_rows, paths)), "missing CoreLib executed user code")
    return {"legacy": dict(legacy), "no_linq_rejected": len(denied) * len(INPUTS),
            "no_core_rejected": len(subset) * len(INPUTS)}


def compare(out, fx, hosts, dll):
    images = dependencies(fx)
    files = [dll, *images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    summary = {"sha256": {str(p): digest(p) for p in files}}
    for small in (False, True):
        label = "optimized" if small else "ordinary"
        data = reference(out, fx, dll, small)
        result, traces = hosts_run(out / (label + "-hosts"), hosts, dll, images, data)
        verify_host(result, data)
        dispatch, managed = map(read_rows, traces)
        counts = validate(data, dispatch, managed, digest(dll), small)
        counts["rows"] = len(data) * len(INPUTS)
        summary[label] = counts
        print("PASS", label, json.dumps(counts))
        if not small:
            summary["missing"] = dependencies_missing(out, hosts, dll, images, data)
            print("PASS", "missing", json.dumps(summary["missing"]))
    (out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    options = parser.parse_args()
    out = options.out.resolve()
    compare(out, options.runtime.resolve(), options.hosts.resolve(), prepare(out))


if __name__ == "__main__":
    main()
