"""Compare the four Single/Double Min<int> and Max<int> selector methods.

Use the Windows x64 10.0.14 runtime, SDK 10.0.403 and both priority hosts from
the same build. Pass --runtime, --hosts and a new --out directory.
"""
import argparse
from collections import Counter
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))
from linked_events import LinkedFrame, parse_events

from average_integer_selector import WRONG, average_steps
from external_cases import build
from migration import require
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, SDK, dependencies, hosts_run, read_rows, verify_host
from sum_selector import SUPPORT


# Compare every result bit before reducing it to the host's Int32. The
# encodings include both zero signs, distinct NaN payloads (including a
# signaling NaN), two finite values, infinities and subnormals.
VALUES = (
    (0, 0x80000000, 0x8000000000000000),
    (1, 0x00000000, 0x0000000000000000),
    (-1, 0x7FC12345, 0x7FF8000000012345),
    (-2147483648, 0xFFC54321, 0xFFF8000000054321),
    (2147483647, 0x7F812345, 0x7FF0000000012345),
    (2, 0xC1040000, 0xC020800000000000),
    (3, 0x40F00000, 0x401E000000000000),
    (4, 0x7F800000, 0x7FF0000000000000),
    (5, 0xFF800000, 0xFFF0000000000000),
    (6, 0x00000001, 0x0000000000000001),
    (7, 0x80000001, 0x8000000000000001),
)
KINDS = (("F", "float", "int", "Single", 32), ("D", "double", "long", "Double", 64))


def converters(symbol, scalar, storage, name, width):
    select, observe = [], []
    for code, row in enumerate(VALUES, 1):
        bits = row[width // 32]
        bits -= (1 << width) if bits >> (width - 1) else 0
        literal = str(bits) + ("L" if width == 64 else "")
        select.append(f"        if (v == {row[0]}) return Convert{symbol}({literal});")
        observe.append(f"        if (bits == {literal}) return trace ^ {code};")
    return f"""
    // Keep the supplied bits as a runtime value. Folding a Single constant
    // can quiet a signaling NaN in the caller before LINQ sees it.
    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
    static {scalar} Convert{symbol}({storage} raw) => BitConverter.Int{width}BitsTo{name}(raw);

    static {scalar} Pick{symbol}(int v)
    {{
        Record(4);
{chr(10).join(select)}
        throw new ArgumentException();
    }}

    static int Observe{symbol}({scalar} value)
    {{
        {storage} bits = BitConverter.{name}ToInt{width}Bits(value);
{chr(10).join(observe)}
        throw new ArgumentException();
    }}

    static {scalar} Fail{symbol}(int v)
    {{
        if (v == 2) throw new ArgumentException();
        return Pick{symbol}(v);
    }}
"""


SUPPLEMENT = """
    static int trace;
    public static void Record(int code) => trace = unchecked(trace * 7 + code);
    static bool Include(int v) => v != 0;
    static int Identity(int v) => v;
"""


def source():
    methods = {f"Probe{symbol}": f"trace = 0; return Observe{symbol}(Pick{symbol}(x));"
               for symbol, *_ in KINDS}
    for op in ("Min", "Max"):
        for symbol, scalar, *_ in KINDS:
            prefix = op + symbol
            fn = f"new Func<int, {scalar}>(Pick{symbol})"
            target = f"Enumerable.{op}<int>"
            observe = f"Observe{symbol}"
            for case, items in (("List", "x 2 3 4 5"), ("Tail", "2 x 3"),
                                ("Zeros", "x 1 0"), ("All", "-1 int.MinValue int.MaxValue"),
                                ("Tiny", "x 6 7"), ("Deferred", "x 2 3")):
                lines = ["var items = new List<int>();"]
                lines += [f"items.Add({v});" for v in items.split()]
                arg = "items"
                if case == "Deferred":
                    lines.append("var query = items.Where(new Func<int, bool>(Include))"
                                 ".Select(new Func<int, int>(Identity));")
                    arg = "query"
                if case == "Tail":
                    lines.append("IReadOnlyList<int> view = items;")
                    arg = "view"
                lines += ["trace = 0;", f"return {observe}({target}({arg}, {fn}));"]
                methods[prefix + case] = "\n        ".join(lines)
            methods[prefix + "Single"] = f"""var a = new int[1];
        a[0] = x;
        trace = 0;
        return {observe}({target}(a, {fn}));"""
            methods[prefix + "Cursor"] = f"""trace = 0;
        return {observe}({target}(new Numbers(0), {fn}));"""
            methods[prefix + "Empty"] = f"""trace = 0;
        try {{ return {observe}({target}(new List<int>(), {fn})); }}
        catch (InvalidOperationException e) {{ return e.HResult ^ trace; }}"""
            missing = f"(Func<int, {scalar}>)null"
            methods[prefix + "Null"] = f"""try {{ return {observe}({target}((int[])null, {missing})); }}
        catch (ArgumentNullException e) {{ return e.ParamName == "source" ? 1 : 2; }}"""
            methods[prefix + "Selector"] = f"""try {{ return {observe}({target}(new int[0], {missing})); }}
        catch (ArgumentNullException e) {{ return e.ParamName == "selector" ? 3 : 4; }}"""
    for op, symbol, scalar, mode in (("Min", "F", "float", 0), ("Max", "D", "double", 2)):
        case = "Masked" if mode else "Fault"
        methods[op + symbol + case] = f"""trace = 0;
        var fn = new Func<int, {scalar}>(Fail{symbol});
        try {{ return Observe{symbol}(Enumerable.{op}<int>(new Numbers({mode}), fn)); }}
        catch (ArgumentException) {{ return trace; }}
        catch (InvalidOperationException) {{ return ~trace; }}"""
    methods["MaxFMutate"] = """trace = 0;
        var items = new List<int>();
        items.Add(1);
        int calls = 0;
        try { return ObserveF(items.Max(v => { ++calls; items.Add(x); GC.Collect(); return PickF(v); })); }
        catch (InvalidOperationException) { return calls ^ (items.Count << 16); }"""
    methods["MinDClosure"] = """var items = new List<int>();
        items.Add(2);
        items.Add(3);
        trace = 0;
        return ObserveD(items.Min(v => PickD(v == 2 ? x : v)));"""
    methods["WrongWidth"] = """return ObserveF(Enumerable.Min<int>(new Wrong(), new Func<int, float>(PickF)));"""
    text, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    text = text.replace("public static class SumCases", SUPPORT + WRONG + "\npublic static class SumCases")
    helpers = SUPPLEMENT + "".join(converters(*args) for args in KINDS)
    return text.replace("    public static int Accelerated", helpers + "    public static int Accelerated"), names


def literal_source():
    # A call with a literal null may have no closed selector TypeSpec.
    methods = {}
    for op in ("Min", "Max"):
        for symbol, scalar, *_ in KINDS:
            for suffix, arg, param in (("Selector", "new int[0]", "selector"), ("Null", "(int[])null", "source")):
                name = op + symbol + suffix
                methods[name] = f"""
    public static int {name}(int x)
    {{
        try {{ return (int)Enumerable.{op}<int>({arg}, (Func<int, {scalar}>)null); }}
        catch (ArgumentNullException e) {{ return e.ParamName == "{param}" ? 1 : 2; }}
    }}"""
    return caller(methods)


def prepare(out, fx, literal=False):
    out.mkdir(parents=True)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}),
                                     encoding="utf-8")
    code, names = literal_source() if literal else source()
    dll = build(out / "caller", "LiteralExtrema" if literal else "FloatingExtrema", code,
                "<OutputType>Exe</OutputType><LangVersion>14</LangVersion></PropertyGroup>")
    data = oracle(out, "default", dll, names, fx / "System.Linq.dll")
    if not literal:
        for symbol, *_ in KINDS:
            require(data["Probe" + symbol] == [4 ^ i for i in range(1, 6)], "changed floating input bits")
    return dll, {key: values for key, values in data.items() if key not in PROBES}


# MethodDef, helper MethodSpec, helper MethodDef, IsNaN and comparison MethodImpl.
SITES = {
    "MinF": ("060000D1", "2B0000A0", "060000D5", "06001D95", "06001DA1"),
    "MinD": ("060000D3", "2B0000A2", "060000D5", "0600120D", "0600121A"),
    "MaxF": ("060000B0", "2B00007D", "060000B4", "06001D95", "06001DA2"),
    "MaxD": ("060000B2", "2B00007F", "060000B4", "0600120D", "0600121B"),
}
TARGETS = {"System.Linq.Enumerable::Min", "System.Linq.Enumerable::Max"}


def check_body(frame, name, x, dll, totals):
    op, width, case = name[:3], name[3], name[4:]
    minimum = op == "Min"
    entry, spec, helper, isnan, comparison = SITES[name[:4]]
    target = "System.Linq.Enumerable::" + op
    require(frame.row[:2] == ("SumCases::" + name, dll) and frame.row[4].startswith("2B") and
            frame.row[5:] == (LINQ, entry, target), name + " entry")
    body, = frame.children
    require(isinstance(body, LinkedFrame) and body.row[3:] == ("IL_0002", spec, LINQ, helper, target + "Float")
            and body.outcome == frame.outcome, name + " closed helper")
    null = case in ("Null", "Selector")
    fault = case in ("Fault", "Masked")
    fail = null or fault or case in ("Empty", "Mutate")
    require(frame.outcome == ("unwind" if fail else "return"), name + " outcome")
    totals[entry] += 1
    steps, step, _, callback, cursor = average_steps(
        body, name, width, case, dll, totals, source=fault or case == "Cursor",
        concrete=case in ("List", "Tail", "Tiny", "All", "Zeros", "Closure", "Mutate"),
        dispose_throws=case == "Masked")
    if null:
        step("0005" if case == "Null" else "000F", "06000555", LINQ, "06000555", "unwind")
        require(next(steps, None) is None, name + " enumerated null source")
        return

    values = {
        "List": [x, 2, 3, 4, 5], "Tail": [2, x, 3], "Tiny": [x, 6, 7], "Zeros": [x, 1, 0],
        "All": [-1, -2147483648, 2147483647], "Single": [x], "Cursor": [1, 2, 3], "Empty": [],
        "Deferred": [x, 2, 3] if x else [2, 3], "Mutate": [1], "Closure": [x, 3],
        "Fault": [1, 2], "Masked": [1, 2],
    }[case]
    label = "SumCases::" + ("Fail" if fault else "Pick") + width
    if case in ("Mutate", "Closure"):
        label = f"::<{name}>b__0"

    def leaf(site, token, definition):
        item = step(site, token, CORE, definition)
        require(isinstance(item, LinkedFrame) and not item.children, name + " expected managed numeric leaf")
        totals["is_nan" if definition == isnan else "compare"] += 1

    # Check the two different loop structures and their exact early exits.
    # The returned value itself comes only from the independent .NET oracle.
    cursor(0, "0015")
    seeking = True
    for i, key in enumerate(values):
        if not i:
            move, current, invoke = "001C", "002A", "002F"
        elif minimum:
            move, current, invoke = "007A", "0049", "004E"
        elif seeking:
            move, current, invoke = "0038", "0045", "004A"
        else:
            move, current, invoke = "007F", "0062", "0067"
        cursor(1, move)
        cursor(2, current)
        step(invoke, "0A000068", CORE, "06001322", "service")
        callback(label, fault and i == 1)
        if fault and i == 1:
            break
        nan = key in (-1, -2147483648, 2147483647)
        if minimum:
            if i:
                leaf("0056", "0A000112", comparison)
            # Only these three fixture values follow a strictly larger
            # running minimum, so those calls skip the second IsNaN test.
            if not i or key not in (2, 5, 7):
                leaf("0068" if i else "0036", "0A0000F7", isnan)
            if nan:
                totals["min_nan_exit"] += 1
                break
        elif seeking:
            leaf("0051", "0A0000F7", isnan)
            seeking = nan
        else:
            leaf("006F", "0A0000F4", comparison)
    else:
        move = "001C" if not values else "007A" if minimum else "0038" if seeking else "007F"
        cursor(1, move, case == "Mutate")
        if not values:
            step("0023", "06000559", LINQ, "06000559", "unwind")
            totals["empty"] += 1
        elif not minimum and seeking:
            totals["max_all_nan"] += 1
    cursor(3, "0089" if minimum else "008E")
    totals["disposals"] += 1
    require(next(steps, None) is None, name + " extra steps")


def validate(data, dispatch, managed, dll):
    frames = list(parse_events(managed))
    require(all(isinstance(f, LinkedFrame) for f in frames), "unexpected unlinked frame")
    calls = [f for f in frames if f.row[7] in TARGETS]
    members = {f.row[4] for f in calls}
    require(len(members) == len(SITES) and not any(row[2] == "1002F" for row in dispatch),
            "missing selector or native dispatch")
    sites = [(r[4], r[5], r[1], r[3]) for r in dispatch if r[2] == "28" and r[3] in members]
    require(sites == [(f.row[0], f.row[2], f.row[3], f.row[4]) for f in calls], "unmatched selector call")
    exits = [(r[4], r[5], r[1], r[3], r[2]) for r in dispatch if r[0] in TARGETS and r[2] in ("20000", "20001")]
    require(exits == [(f.row[0], f.row[2], f.row[3], f.row[6], "20000" if f.outcome == "return" else "20001")
                      for f in calls], "unmatched selector exit")
    totals = Counter()
    cases = ((name, x) for name in data if not name.startswith("Probe") for x in INPUTS)
    for frame, (name, x) in zip(calls, cases, strict=True):
        check_body(frame, name, x, dll, totals)
    return dict(totals)


def run_cases(out, fx, hosts, literal):
    images = dependencies(fx)
    dll, data = prepare(out, fx, literal)
    wrong = {} if literal else {"WrongWidth": data.pop("WrongWidth")}
    files = [dll, *images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    hashes = {str(path): digest(path) for path in files}
    result, paths = hosts_run(out / "loaded", hosts, dll, images, data)
    verify_host(result, data)
    totals = validate(data, *map(read_rows, paths), digest(dll))
    if wrong:
        rejected, paths = hosts_run(out / "wrong-width", hosts, dll, images, wrong)
        verify_host(rejected, wrong, wrong)
        require(all(not read_rows(path) for path in paths), "wrong iterator entered a method body")

    subset = data if literal else {prefix + k: data[prefix + k] for prefix in SITES for k in ("List", "Cursor")}
    no_core = [image for image in images if image.name != "System.Private.CoreLib.dll"]
    missing, paths = hosts_run(out / "no-core", hosts, dll, no_core, subset)
    verify_host(missing, subset, subset, 5)
    require(all(not read_rows(path) for path in paths), "executed without CoreLib")
    no_linq = [image for image in images if image.name != "System.Linq.dll"]
    legacy, paths = hosts_run(out / "no-linq", hosts, dll, no_linq, subset)
    if literal:
        verify_host(legacy, subset, subset, 5, "unsupported Enumerable MethodSpec")
        require(all(not read_rows(path) for path in paths), "missing implementation accepted a literal null call")
    else:
        verify_host(legacy, subset, [name for name in subset if name.endswith("Cursor")])
        require(not any(row[5] == LINQ for row in read_rows(paths[1])), "missing LINQ entered an IL body")
        operations = [row[3] for row in read_rows(paths[0]) if row[2] == "1002F"]
        expected = ["0000005B" if prefix.startswith("Min") else "0000005A" for prefix in SITES for _ in INPUTS]
        require(operations == expected, "changed prior path without LINQ")
    require(hashes == {str(path): digest(path) for path in files}, "changed build or fixture")
    rows = len(INPUTS) * sum(not name.startswith("Probe") for name in data)
    summary = {"rows": rows, "loaded": totals, "sha256": hashes}
    (out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print("PASS", rows, "floating selector rows", totals)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    for literal in (False, True):
        out = args.out.resolve() / "literals" if literal else args.out.resolve()
        run_cases(out, args.runtime.resolve(), args.hosts.resolve(), literal)


if __name__ == "__main__":
    main()
