"""Exercise exact Int32-source, signed-integer selector terminals in both hosts.

Run with Python 3.11+, .NET SDK 10.0.403 and the Windows x64 10.0.14 runtime.
Use --hosts with the two priority hosts from one build and --out with a new directory.
"""
import argparse
from collections import Counter
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))
from linked_events import LinkedFrame, parse_events

from external_cases import build
from migration import require
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, SDK, dependencies, hosts_run, read_rows, verify_host
from sum_selector import SUPPORT


# Reuse the source and iterator type from the Sum selector cases. Its Dispose
# marks the event stream and optionally replaces the selector's exception.
# The closed GetEnumerator result does not make the receiver itself an
# IEnumerator<int>. Its implemented Current returns Int64 and must not bind.
WRONG = r"""
sealed class Wrong : IEnumerable<int>, IEnumerator<long>
{
    public IEnumerator<int> GetEnumerator() => new Numbers(0);
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    public long Current => 11L;
    object IEnumerator.Current => Current;
    public bool MoveNext() => false;
    public void Reset() => throw new NotSupportedException();
    public void Dispose() { }
}
"""

HELPERS = r"""
    static int trace;
    public static void Record(int code) => trace = unchecked(trace * 7 + code);
    static int Score(int v) { Record(4); return v; }
    static long Wide(int v) { Record(4); return ((long)v << 32) | 19L; }
    static long Scale(int v) => ((long)v << 30) + 11L;
    static int Fold(long v) => unchecked((int)(v >> 32) + (int)v * 11);
    static bool Include(int v) => v != 0;

    static int Fail(int v)
    {
        Record(4);
        if (v == 2) throw new ArgumentException();
        return v;
    }

    static long NegativeLimit(int v)
    {
        Record(4);
        return v == 1 ? long.MinValue : -1;
    }

    static long Limit(int v)
    {
        Record(4);
        if (v == 2) return 1;
        return v == 1 ? long.MaxValue : -1;
    }
"""


def source():
    methods = {}
    values = """var items = new List<int>();
        items.Add(7);
        items.Add(x);
        items.Add(-3);
        items.Add(x);
        trace = 0;
        """
    for op in ("Min", "Max"):
        methods[op + "List"] = values + f"""
        int result = items.{op}(new Func<int, int>(Score));
        return result ^ trace;"""
        methods[op + "Wide"] = values + f"""
        long result = items.{op}(new Func<int, long>(Wide));
        return Fold(result) ^ trace;"""
        view = "IList<int>" if op == "Min" else "IReadOnlyList<int>"
        methods[op + "Interface"] = values + f"""
        {view} source = items;
        return source.{op}(new Func<int, int>(Score)) ^ trace;"""
        methods[op + "WideNull"] = f"""try {{ return Fold(new int[0].{op}((Func<int, long>)null)); }}
        catch (ArgumentNullException e) {{ return e.ParamName == "selector" ? 7 : 8; }}"""
        methods[op + "Cursor"] = f"""trace = 0;
        int result = Enumerable.{op}(new Numbers(0), new Func<int, int>(Score));
        return result ^ trace;"""
        methods[op + "WideCursor"] = f"""trace = 0;
        long result = Enumerable.{op}(new Numbers(0), new Func<int, long>(Wide));
        return Fold(result) ^ trace;"""
        methods[op + "Deferred"] = values + f"""
        var query = items.Where(new Func<int, bool>(Include)).Select(new Func<int, int>(Score));
        long result = query.{op}(new Func<int, long>(Wide));
        return Fold(result) ^ trace;"""
        methods[op + "Empty"] = f"""try {{ return new List<int>().{op}(new Func<int, int>(Score)); }}
        catch (InvalidOperationException e) {{ return e.HResult; }}"""
        methods[op + "Null"] = f"""try {{ return Enumerable.{op}((int[])null, (Func<int, int>)null); }}
        catch (ArgumentNullException e) {{ return e.ParamName == "source" ? 3 : 4; }}"""
        methods[op + "BadSelector"] = f"""try {{ return Enumerable.{op}(new int[0], (Func<int, int>)null); }}
        catch (ArgumentNullException e) {{ return e.ParamName == "selector" ? 5 : 6; }}"""
        methods[op + "Mutate"] = values + f"""
        int calls = 0;
        try {{ return items.{op}(v => {{ ++calls; items.Add(x); GC.Collect(); return v; }}); }}
        catch (InvalidOperationException) {{ return calls ^ (items.Count << 16); }}"""
        methods[op + "Fault"] = f"""trace = 0;
        try {{ return Enumerable.{op}(new Numbers(0), new Func<int, int>(Fail)); }}
        catch (ArgumentException) {{ return trace; }}"""
        methods[op + "Masked"] = f"""trace = 0;
        try {{ return Enumerable.{op}(new Numbers(2), new Func<int, int>(Fail)); }}
        catch (ArgumentException) {{ return -1; }}
        catch (InvalidOperationException) {{ return trace; }}"""
        methods[op + "Single"] = f"""var data = new int[1];
        data[0] = x;
        trace = 0;
        return data.{op}(new Func<int, int>(Score)) ^ trace;"""

    methods["SumWide"] = values + """
        long value = items.Sum(new Func<int, long>(Scale));
        return Fold(value) ^ trace;"""
    methods["SumOverflow"] = """trace = 0;
        try { return Fold(Enumerable.Sum(new Numbers(0), new Func<int, long>(Limit))); }
        catch (OverflowException) { return trace; }"""
    methods["SumUnderflow"] = """trace = 0;
        try { return Fold(Enumerable.Sum(new Numbers(0), new Func<int, long>(NegativeLimit))); }
        catch (OverflowException) { return trace; }"""
    methods["SumEmpty"] = """return Fold(new List<int>().Sum(new Func<int, long>(Wide)));"""
    methods["Generic"] = """var data = new int[2];
        data[0] = x;
        data[1] = -1;
        var score = new Func<int, int>(Score);
        trace = 0;
        return data.Min<int, int>(score) ^ data.Max<int, int>(score) ^ trace;"""
    methods["WrongWidth"] = """return Enumerable.Min(new Wrong(), new Func<int, int>(Score));"""
    text, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    text = text.replace("public static class SumCases", SUPPORT + WRONG + "\npublic static class SumCases")
    return text.replace("    public static int Accelerated", HELPERS + "    public static int Accelerated"), names


def prepare(out, fx):
    out.mkdir(parents=True)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}),
                                     encoding="utf-8")
    code, names = source()
    dll = build(out / "caller", "IntegerSelector", code,
                "<OutputType>Exe</OutputType><LangVersion>14</LangVersion></PropertyGroup>")
    data = oracle(out, "default", dll, names, fx / "System.Linq.dll")
    return dll, {key: values for key, values in data.items() if key not in PROBES}


# Public MethodDef, inner MethodSpec, implementation MethodDef, comparison.
# The constrained. prefix, rather than the following call, owns the IL site.
SITES = {
    ("Min", False): ("060000CB", "2B00009C", "060000CF", "0A000112", "06001694"),
    ("Min", True): ("060000CD", "2B00009E", "060000CF", "0A000112", "06001726"),
    ("Max", False): ("060000AA", "2B000079", "060000AE", "0A0000F4", "06001696"),
    ("Max", True): ("060000AC", "2B00007B", "060000AE", "0A0000F4", "06001728"),
    ("Sum", True): ("0600011C", "2B0000E0", "06000120", None, None),
}
TARGETS = {"System.Linq.Enumerable::" + op for op, _ in SITES}


def check_body(frame, name, x, dll, totals):
    op, case = name[:3], name[3:]
    wide = op == "Sum" or case in ("Wide", "WideCursor", "WideNull", "Deferred")
    entry, spec, helper, operand, comparison = SITES[op, wide]
    require(frame.row[:2] == ("SumCases::" + name, dll) and frame.row[4].startswith("2B") and
            frame.row[5:] == (LINQ, entry, "System.Linq.Enumerable::" + op), name + " entry")
    body, = frame.children
    require(isinstance(body, LinkedFrame) and body.row[3:7] == ("IL_0002", spec, LINQ, helper)
            and body.outcome == frame.outcome, name + " closed helper")
    null = case in ("Null", "WideNull", "BadSelector")
    empty = case == "Empty" and op != "Sum"
    fault = case in ("Fault", "Masked")
    overflow = case in ("Overflow", "Underflow")
    fail = null or empty or fault or overflow or case == "Mutate"
    require(frame.outcome == ("unwind" if fail else "return"), name + " exit")
    totals[entry] += 1
    steps = iter(body.children)

    def step(site, token, target, definition, event="return"):
        item = next(steps, None)
        require(item is not None and item.row[3:7] == ("IL_" + site, token, target, definition) and
                (item.outcome if isinstance(item, LinkedFrame) else item.event) == event, name + " site " + site)
        return item

    def callback(label, throws=False):
        first, last = next(steps), next(steps)
        require(first.row == last.row and first.row[5] == dll and first.event == "callback" and
                last.event == ("callback-unwind" if throws else "callback-return") and
                first.row[7].endswith(label), name + " callback " + label)
        totals["callbacks"] += 1

    source = case in ("Cursor", "WideCursor", "Fault", "Masked") or overflow
    concrete = case in ("List", "Wide", "Interface", "Mutate")

    def cursor(slot, site, throws=False):
        token = ("0A000043", "0A000026", "0A000044", "0A000027")[slot]
        if concrete:
            target = ("0600A470", "0600A48F", "0600A490", "0600A48E")[slot]
            item = step(site, token, CORE, target, "unwind" if throws else "return")
            if throws:
                require(any(e.event == "throw" and e.row[5:7] == (CORE, "06002495")
                            for e in item.events()), name + " list version")
            totals["list_slots"] += 1
        elif case == "Deferred":
            step(site, token, LINQ, ("060001CD", "060003A2", "060001CA", "060001CC")[slot])
        else:
            target = ("0600A411", "0600A147", "0600A412", "060015A4")[slot]
            step(site, token, CORE, target, "service")
            if source:
                callback("Numbers::" + ("GetEnumerator", "MoveNext", "get_Current", "Dispose")[slot],
                         slot == 3 and case == "Masked")

    if null:
        step("0005" if case == "Null" else "000F", "06000555", LINQ, "06000555", "unwind")
        require(next(steps, None) is None, name + " enumerated null source")
        return

    if op == "Sum":
        step("0014", "0A000165", CORE, "06001740")
    cursor(0, "0021" if op == "Sum" else "0015")
    count = {"Empty": 0, "Mutate": 1, "Single": 1, "Cursor": 3, "WideCursor": 3}.get(case, 4)
    if fault or overflow or (case == "Deferred" and x == 0):
        count = 2
    for i in range(count):
        cursor(1, "0050" if op == "Sum" else "0056" if i else "001C")
        cursor(2, "002A" if op == "Sum" or not i else "0039")
        step("0033" if op == "Sum" else "003E" if i else "002F", "0A000068", CORE, "06001322", "service")
        if fault:
            label = "SumCases::Fail"
        elif overflow:
            label = "SumCases::Limit" if case == "Overflow" else "SumCases::NegativeLimit"
        elif op == "Sum":
            label = "SumCases::Scale"
        elif case == "Mutate":
            label = f"::<{name}>b__0"
        else:
            label = "SumCases::Wide" if wide else "SumCases::Score"
        callback(label, fault and i == 1)
        if op == "Sum":
            step("0038", "2B000011", CORE, "06001742")
            thrown = overflow and i == 1
            add = step("0043", "0A000069", CORE, "06001711", "unwind" if thrown else "return")
            if thrown:
                event, = add.children
                require(event.event == "throw" and event.row[1:4] == (CORE, "06001711", "IL_0002"),
                        name + " checked addition")
                totals["overflow"] += 1
        elif i and not fault:
            compare = step("0046", operand, CORE, comparison)
            require(not compare.children, name + " unexpected comparison service")
            totals["comparisons"] += 1

    if not fault and not overflow:
        cursor(1, "0050" if op == "Sum" else "001C" if empty else "0056", case == "Mutate")
    if empty:
        step("0023", "06000559", LINQ, "06000559", "unwind")
    cursor(3, "005D" if op == "Sum" else "0065")
    totals["disposals"] += 1
    if op == "Sum" and not overflow:
        step("0064", "2B0000E4", CORE, "06001744")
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
    cases = ((name, x) for name in data for x in INPUTS)
    for frame, (name, x) in zip(calls, cases, strict=True):
        check_body(frame, name, x, dll, totals)
    return dict(totals)


def run_cases(out, fx, hosts):
    images = dependencies(fx)
    dll, data = prepare(out, fx)
    wrong = {"WrongWidth": data.pop("WrongWidth")}
    other = {"Generic": data.pop("Generic")}
    files = [dll, *images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    hashes = {str(path): digest(path) for path in files}

    result, paths = hosts_run(out / "loaded", hosts, dll, images, data)
    verify_host(result, data)
    totals = validate(data, *map(read_rows, paths), digest(dll))

    rejected, paths = hosts_run(out / "wrong-width", hosts, dll, images, wrong)
    verify_host(rejected, wrong, wrong)
    require(all(not read_rows(path) for path in paths), "wrong iterator reached a method body")

    # Min<TSource,TResult> and Max<TSource,TResult> have the same closed
    # arguments here. They must not be mistaken for the integer selectors.
    neighbor, paths = hosts_run(out / "generic", hosts, dll, images, other)
    verify_host(neighbor, other)
    require(not any(row[7] in TARGETS for row in read_rows(paths[1])), "wrong generic overload")
    operations = [row[3] for row in read_rows(paths[0]) if row[2] == "1002F"]
    require(operations == ["0000001F", "00000020"] * len(INPUTS), "changed generic dispatch")

    subset = {k: data[k] for k in ("MinList", "MinWide", "MaxList", "MaxWide", "SumWide", "MinCursor")}
    no_core = [image for image in images if image.name != "System.Private.CoreLib.dll"]
    missing, paths = hosts_run(out / "no-core", hosts, dll, no_core, subset)
    verify_host(missing, subset, subset, 5)
    require(all(not read_rows(path) for path in paths), "executed without CoreLib")
    no_linq = [image for image in images if image.name != "System.Linq.dll"]
    legacy, paths = hosts_run(out / "no-linq", hosts, dll, no_linq, subset)
    verify_host(legacy, subset, ("MinCursor",))
    require(not any(row[5] == LINQ for row in read_rows(paths[1])), "missing LINQ entered an IL body")
    operations = [row[3] for row in read_rows(paths[0]) if row[2] == "1002F"]
    expected = ("0000001F", "0000005B", "00000020", "0000005A", "00000058")
    require(operations == [op for op in expected for _ in INPUTS], "changed prior path without LINQ")
    require(hashes == {str(path): digest(path) for path in files}, "changed build or fixture")
    summary = {"rows": len(data) * len(INPUTS), "loaded": totals, "sha256": hashes}
    (out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print("PASS", summary["rows"], "integer selector rows", totals)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    run_cases(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())


if __name__ == "__main__":
    main()
