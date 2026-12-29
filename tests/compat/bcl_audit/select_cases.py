"""Check deferred Select<int, int?> and Select<int, long?> in dual NovaCLR hosts."""
import argparse
from collections import Counter
import json
from pathlib import Path

from external_cases import build
from migration import require
from sum_cases import INPUTS, PROBES, caller, digest, run
from sum_int64 import CORE, LINQ, SDK, dependencies, hosts_run, read_rows, verify_host
from linked_events import LinkedEvent, LinkedFrame, parse_events
from sum_nullable import (NAME, SELECT_ROOT, check_call, check_dispatch, check_service, validate_constructor,
                          validate_select)


def source():
    methods = {}
    switch = 'AppContext.SetSwitch("System.Linq.Enumerable.IsSizeOptimized", true);'
    for stem, scalar in (("Int", "int"), ("Long", "long")):
        optional = scalar + "?"
        mapping = f"Func<int, {optional}>"
        start = """var a = new int[3];
        a[0] = 1; a[1] = 2; a[2] = 3;
        int calls = 0;
        """
        capture = start + f"""{mapping} map = item =>
        {{
            ++calls;
            GC.Collect();
            return item == 2 ? null : item + (x & 255);
        }};
        var query = a.Select(map);
        if (calls != 0) return -101;
        a[2] = 6;
        var first = query.Sum();
        a[0] = 5;
        """
        finish = """var second = query.Sum();
        return (calls << 19) ^ ((int)first.GetValueOrDefault() << 10) ^ (int)second.GetValueOrDefault();"""
        methods[stem + "Repeat"] = capture + finish
        methods[stem + "Optimized"] = (switch + "\n        " + capture + switch.replace("true", "false") +
                                        "\n        " + finish)
        methods[stem + "Retry"] = start + f"""{mapping} map = item =>
        {{
            if (++calls == 2) throw new ArgumentException();
            return item == 2 ? null : item + (x & 255);
        }};
        var query = a.Select(map);
        try {{ query.Sum(); return -102; }}
        catch (ArgumentException) {{ a[2] = 9; }}
        var result = query.Sum();
        return (calls << 16) ^ (int)result.GetValueOrDefault();"""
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
        Console.WriteLine(new int[1].Select(v => (int?)v).GetType().Name);""")
    return program, names


def prepare(out):
    out.mkdir(parents=True)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}),
                                     encoding="utf-8")
    code, _ = source()
    return build(out / "caller", "SelectCases", code,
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


def check_move(frame, action, name, dll, small, first, counts, site="004F"):
    fault = action == "fault"
    children = check_call(frame, site, "0A000026", LINQ, "060002E9" if small else "060002BA",
                          "unwind" if fault else "return")
    counts["move"] += 1
    if small:
        if first:
            check_service(children[0], "0018", "0A000024", "0600A411")
            children = children[1:]
        check_service(children[0], "002F", "0A000026", "0600A147")
        children = children[1:]
    if action == "end":
        dispose, = children
        require(not check_call(dispose, "0055" if small else "003F", "0A000310", LINQ, "060001CC"),
                "missing end cleanup")
        counts["end_dispose"] += 1
        return
    if small:
        check_service(children[0], "0043", "0A000025", "0600A412")
        children = children[1:]
    invoke, enter, leave = children
    check_service(invoke, "0048" if small else "0032", "0A000298", "06001322")
    outcome = "callback-unwind" if fault else "callback-return"
    require(isinstance(enter, LinkedEvent) and enter.event == "callback" and enter.row[5] == dll and
            "<" + name + ">" in enter.row[7] and leave == LinkedEvent(enter.row, outcome), "wrong listener")
    counts[outcome] += 1


def check_sum(frame, name, dll, small, second, counts):
    long = name.startswith("Long")
    retry = name.endswith("Retry") and not second
    outcome = "unwind" if retry else "return"
    require(frame.row[:2] == ("SumCases::" + name, dll) and frame.outcome == outcome and
            frame.row[5:] == (LINQ, "06000116" if long else "06000115", NAME), "wrong consumer")
    body, = frame.children
    children = check_call(body, "0001", "2B0000DA" if long else "2B0000D9", LINQ, "0600011A", outcome)
    nested = [item for item in children if item.row[5] == LINQ]
    expected = ["open", "next", "current"]
    expected += ["fault"] if retry else ["next", "current", "next", "current", "end"]
    expected.append("dispose")
    for i, (item, action) in enumerate(zip(nested, expected, strict=True)):
        if action == "open":
            events = check_call(item, "0017", "0A000063", LINQ, "060001CD")
            if second:
                clone, = events
                ctor, = check_call(clone, "0016", "0A000255", LINQ, "060002EC" if small else "060002B9")
                validate_constructor(ctor, small, True)
                counts["clone"] += 1
            else:
                thread, = events
                check_service(thread, "000E", "0A000254", "06000548")
        elif action == "current":
            require(not check_call(item, "0020", "0A000064", LINQ, "060001CA"), "wrong iterator Current")
            counts["current"] += 1
        elif action == "dispose":
            require(not check_call(item, "005C", "0A000027", LINQ, "060001CC"), "missing Sum cleanup")
            counts["finally_dispose"] += 1
        else:
            check_move(item, action, name, dll, small, i == 1, counts)
    counts[outcome] += 1


def validate(data, dispatch, managed, dll, small):
    roots = list(parse_events(managed))
    require(all(isinstance(f, LinkedFrame) for f in roots), "legacy root")
    check_dispatch(dispatch, managed, roots, dll, 4)
    counts = Counter()
    pending = iter(roots)
    for name in data:
        for _ in INPUTS:
            frame = next(pending)
            require(frame.row[:2] == ("SumCases::" + name, dll) and frame.row[5:] == SELECT_ROOT and
                    frame.row[4].startswith("2B"), "wrong producer")
            if "Null" in name:
                require(frame.outcome == "unwind", "accepted null argument")
                site = "000F" if name.endswith("NullSelector") else "0005"
                helper, = frame.children
                _, ctor, fault = check_call(helper, site, "06000555", LINQ, "06000555", "unwind")
                check_service(ctor, "0006", "0A000657", "06000C95")
                require(isinstance(fault, LinkedEvent) and fault.event == "throw" and
                        fault.row[3] == "IL_000B", "null argument throw")
                counts["selector_null" if site == "000F" else "source_null"] += 1
                continue
            validate_select(frame, dll, counts, small)
            for second in (False, True):
                check_sum(next(pending), name, dll, small, second, counts)
    require(next(pending, None) is None, "unexpected trailing calls")
    return counts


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
