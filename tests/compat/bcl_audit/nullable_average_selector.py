"""Check Average<int> with Func<int,int?> and Func<int,long?> using the original IL.

Run with Python 3.11+, .NET SDK 10.0.403 and the Windows x64 10.0.14 runtime.
Use --hosts with the two priority hosts from one build and --out with a new directory.
"""
import argparse
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))
from linked_events import LinkedFrame

from external_cases import build
from migration import require
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, SDK, dependencies, hosts_run, read_rows, verify_host
import average_integer_selector as average
from sum_selector import SUPPORT


HELPERS = r"""
    static int trace;
    public static void Record(int code) => trace = unchecked(trace * 7 + code);
    static bool Include(int v) => v != 0;
    static int Identity(int v) => v;

    static int? Score(int v)
    {
        Record(4);
        if (v == 0) return null;
        return v == 1 ? 0 : v;
    }

    static long? Wide(int v)
    {
        Record(4);
        if (v == 0) return null;
        return v == 1 ? 0L : ((long)v << 30) + 19L;
    }

    static int Fold(double? value)
    {
        if (!value.HasValue) return trace ^ 76831;
        long bits = BitConverter.DoubleToInt64Bits(value.GetValueOrDefault());
        return unchecked((int)bits ^ (int)(bits >> 32) ^ trace);
    }

    static int? Fail(int v)
    {
        Record(4);
        if (v == 2) throw new ArgumentException();
        return null;
    }

    static int? FailAfter(int v)
    {
        Record(4);
        if (v == 2) throw new ArgumentException();
        return v;
    }

    static long? Missing(int v) { Record(4); return null; }

    static long? Limit(int v)
    {
        Record(4);
        if (v == 2) return null;
        return v == 1 ? long.MaxValue : 1;
    }

    static long? Negative(int v)
    {
        Record(4);
        if (v == 2) return null;
        return v == 1 ? long.MinValue : -1;
    }

    static long? Cancel(int v)
    {
        Record(4);
        return v == 1 ? 1L << 60 : v == 2 ? 3L : -(1L << 60);
    }
"""


def source():
    methods = {}
    values = """var items = new List<int>();
        items.Add(0);
        items.Add(x);
        items.Add(1);
        items.Add(0);
        items.Add(x);
        items.Add(-2);
        trace = 0;
        """
    for width, tag, score in (("Int", "int?", "Score"), ("Long", "long?", "Wide")):
        fn = f"new Func<int, {tag}>({score})"
        methods[width + "List"] = values + f"return Fold(items.Average({fn}));"
        methods[width + "Interface"] = values + f"""
        IReadOnlyList<int> view = items;
        return Fold(view.Average({fn}));"""
        methods[width + "Single"] = f"""var items = new int[1];
        items[0] = x;
        trace = 0;
        return Fold(items.Average({fn}));"""
        methods[width + "Deferred"] = values + f"""
        var query = items.Where(new Func<int, bool>(Include)).Select(new Func<int, int>(Identity));
        return Fold(query.Average({fn}));"""
        methods[width + "Cursor"] = f"""trace = 0;
        return Fold(Enumerable.Average(new Numbers(0), {fn}));"""
        methods[width + "Empty"] = f"""trace = 0;
        return Fold(new List<int>().Average({fn}));"""
        methods[width + "Absent"] = f"""trace = 0;
        var values = new List<int>();
        values.Add(0);
        values.Add(0);
        return Fold(values.Average({fn}));"""
        methods[width + "Source"] = f"""try {{ return Fold(Enumerable.Average((int[])null, {fn})); }}
        catch (ArgumentNullException e) {{ return e.ParamName == "source" ? 1 : 2; }}"""
        methods[width + "Null"] = f"""try {{ return Fold(Enumerable.Average((int[])null, (Func<int, {tag}>)null)); }}
        catch (ArgumentNullException e) {{ return e.ParamName == "source" ? 3 : 4; }}"""
        methods[width + "Selector"] = f"""try {{ return Fold(new int[0].Average((Func<int, {tag}>)null)); }}
        catch (ArgumentNullException e) {{ return e.ParamName == "selector" ? 5 : 6; }}"""

    methods["IntMutate"] = values + """
        int calls = 0;
        try { return Fold(items.Average(v => { ++calls; items.Add(x); GC.Collect(); return (int?)null; })); }
        catch (InvalidOperationException) { return calls ^ (items.Count << 16); }"""
    methods["LongClosure"] = values + """
        return Fold(items.Average(v => { Record(4); return v == 0 ? (long?)null : ((long)v << 29) - x; }));"""
    methods["LongCancel"] = """trace = 0;
        return Fold(Enumerable.Average(new Numbers(0), new Func<int, long?>(Cancel)));"""
    methods["LongDispose"] = """trace = 0;
        try { return Fold(Enumerable.Average(new Numbers(2), new Func<int, long?>(Wide))); }
        catch (InvalidOperationException) { return ~trace; }"""
    methods["LongExhausted"] = """trace = 0;
        return Fold(Enumerable.Average(new Numbers(0), new Func<int, long?>(Missing)));"""
    methods["LongNoValueFault"] = """trace = 0;
        try { return Fold(Enumerable.Average(new Numbers(2), new Func<int, long?>(Missing))); }
        catch (InvalidOperationException) { return ~trace; }"""
    methods["IntAfter"] = """trace = 0;
        try { return Fold(Enumerable.Average(new Numbers(0), new Func<int, int?>(FailAfter))); }
        catch (ArgumentException) { return trace; }"""
    methods["LongMaskedOverflow"] = """trace = 0;
        try { return Fold(Enumerable.Average(new Numbers(2), new Func<int, long?>(Limit))); }
        catch (OverflowException) { return trace; }
        catch (InvalidOperationException) { return ~trace; }"""
    for case, mode in (("Fault", 0), ("Masked", 2)):
        methods["Int" + case] = f"""trace = 0;
        try {{ return Fold(Enumerable.Average(new Numbers({mode}), new Func<int, int?>(Fail))); }}
        catch (ArgumentException) {{ return trace; }}
        catch (InvalidOperationException) {{ return ~trace; }}"""
    for case, fn in (("Overflow", "Limit"), ("Underflow", "Negative")):
        methods["Long" + case] = f"""trace = 0;
        try {{ return Fold(Enumerable.Average(new Numbers(0), new Func<int, long?>({fn}))); }}
        catch (OverflowException) {{ return trace; }}"""
    methods["WrongWidth"] = """return Fold(Enumerable.Average(new Wrong(), new Func<int, int?>(Score)));"""
    text, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    text = text.replace("public static class SumCases", SUPPORT + average.WRONG + "\npublic static class SumCases")
    return text.replace("    public static int Accelerated", HELPERS + "    public static int Accelerated"), names


def literal_source():
    # This image never constructs either closed selector. Roslyn can emit
    # ldnull and a MethodSpec with no corresponding Func TypeSpec.
    methods = {}
    for width, tag in (("Int", "int?"), ("Long", "long?")):
        for case, receiver, param in (("Selector", "new int[0]", "selector"), ("Null", "(int[])null", "source")):
            name = width + case
            methods[name] = f"""
    public static int {name}(int x)
    {{
        try {{ return Enumerable.Average({receiver}, (Func<int, {tag}>)null).HasValue ? 9 : 8; }}
        catch (ArgumentNullException e) {{ return e.ParamName == "{param}" ? 5 : 6; }}
    }}"""
    return caller(methods)


def prepare(out, fx, literal=False):
    out.mkdir(parents=True)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}),
                                     encoding="utf-8")
    code, names = literal_source() if literal else source()
    dll = build(out / "caller", "LiteralAverage" if literal else "NullableAverage", code,
                "<OutputType>Exe</OutputType><LangVersion>14</LangVersion></PropertyGroup>")
    data = oracle(out, "default", dll, names, fx / "System.Linq.dll")
    return dll, {key: values for key, values in data.items() if key not in PROBES}


SITES = {"Int": ("06000034", "2B000021"), "Long": ("06000035", "2B000022")}


def check_body(frame, name, x, dll, totals):
    width = "Int" if name.startswith("Int") else "Long"
    case = name[len(width):]
    entry, spec = SITES[width]
    require(frame.row[:2] == ("SumCases::" + name, dll) and frame.row[4].startswith("2B") and
            frame.row[5:] == (LINQ, entry, "System.Linq.Enumerable::Average"), name + " entry")
    body, = frame.children
    require(isinstance(body, LinkedFrame) and body.row[3:7] == ("IL_0002", spec, LINQ, "06000039") and
            body.outcome == frame.outcome, name + " closed helper")
    null = case in ("Null", "Source", "Selector")
    fault = case in ("Fault", "Masked", "After")
    overflow = case in ("Overflow", "Underflow", "MaskedOverflow")
    dispose_throws = case in ("Masked", "Dispose", "NoValueFault", "MaskedOverflow")
    fail = null or fault or overflow or dispose_throws or case == "Mutate"
    require(frame.outcome == ("unwind" if fail else "return"), name + " exit")
    totals[entry] += 1
    source = fault or overflow or case in ("Cursor", "Cancel", "Dispose", "Exhausted", "NoValueFault")
    concrete = case in ("List", "Interface", "Mutate", "Closure", "Absent")
    steps, step, create_checked, callback, cursor = average.average_steps(
        body, name, width, case, dll, totals, source=source,
        concrete=concrete, dispose_throws=dispose_throws)
    if null:
        step("000F" if case == "Selector" else "0005", "06000555", LINQ, "06000555", "unwind")
        require(next(steps, None) is None, name + " enumerated after null argument")
        return

    # The helper seeks the first non-null projection, then switches loops.
    # A projected zero is present and must contribute to the denominator.
    if fault:
        present = [case == "After", False]
        label = "SumCases::FailAfter" if case == "After" else "SumCases::Fail"
    elif overflow:
        present = [True, False, True]
        label = "SumCases::Negative" if case == "Underflow" else "SumCases::Limit"
    elif case in ("Exhausted", "NoValueFault"):
        present = [False] * 3
        label = "SumCases::Missing"
    elif case == "Cancel":
        present = [True] * 3
        label = "SumCases::Cancel"
    else:
        present = {
            "Absent": [False, False], "Empty": [], "Single": [x != 0], "Mutate": [False],
            "Cursor": [True] * 3, "Dispose": [True] * 3, "Deferred": [True] * (4 if x else 2),
        }.get(case, [False, x != 0, True, False, x != 0, True])
        label = "SumCases::Wide" if width == "Long" else "SumCases::Score"
        if case in ("Mutate", "Closure"):
            label = f"::<{name}>b__0"

    cursor(0, "0015")
    found = False
    for i, include in enumerate(present):
        cursor(1, "008C" if found else "00C0")
        cursor(2, "0053" if found else "0022")
        step("0058" if found else "0027", "0A00006C", CORE, "06001322", "service")
        callback(label, fault and i == 1)
        if fault and i == 1:
            break
        step("0060" if found else "002F", "0A00006D", CORE, "06001AD2")
        totals["has_value"] += 1
        if not include:
            totals["skipped"] += 1
            continue
        step("006A" if found else "003B", "0A00006E", CORE, "06001AD4")
        totals["payloads"] += 1
        create_checked("006F" if found else "0040", "2B000011")
        if found:
            add = step("007A", "0A000069", CORE, "06001711", "unwind" if overflow else "return")
            totals["checked_add"] += 1
            if overflow:
                event, = add.children
                require(event.event == "throw" and event.row[1:4] == (CORE, "06001711", "IL_0002"),
                        name + " checked addition")
                totals["overflow"] += 1
        found = True

    if not fault and not overflow:
        cursor(1, "008C" if found else "00C0", case == "Mutate")
        if found:
            create_checked("0094", "2B00001F", True)
            create_checked("00A0", "2B000020", True)
            divide = step("00AB", "0A00006B", CORE, "0600124A")
            require(not divide.children, name + " unexpected division service")
            step("00B6", "0A00006F", CORE, "06001AD1")
            totals["double_results"] += 1
        elif case != "Mutate":
            totals["null_results"] += 1
    cursor(3, "00DC")
    totals["disposals"] += 1
    require(next(steps, None) is None, name + " extra steps")


def check_literals(out, fx, hosts):
    dll, data = prepare(out, fx, literal=True)
    images = dependencies(fx)
    result, paths = hosts_run(out / "loaded", hosts, dll, images, data)
    verify_host(result, data)
    totals = average.validate(data, *map(read_rows, paths), digest(dll), inspect=check_body)
    no_linq = [image for image in images if image.name != "System.Linq.dll"]
    rejected, paths = hosts_run(out / "no-linq", hosts, dll, no_linq, data)
    verify_host(rejected, data, data, 5, "unsupported Enumerable MethodSpec")
    require(all(not read_rows(path) for path in paths), "null-only call bypassed linked implementation")
    summary = {"rows": len(data) * len(INPUTS), "loaded": totals, "sha256": digest(dll)}
    (out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print("PASS", summary["rows"], "null selector literal rows", totals)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    average.run_cases(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve(),
                      fixture=prepare, inspect=check_body, nullable=True)
    check_literals(args.out.resolve() / "literals", args.runtime.resolve(), args.hosts.resolve())


if __name__ == "__main__":
    main()
