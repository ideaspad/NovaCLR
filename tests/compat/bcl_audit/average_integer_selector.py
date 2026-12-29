"""Check Average<int> with Func<int,int> and Func<int,long> using the original IL.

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
    static long Wide(int v) { Record(4); return ((long)v << 30) + 19L; }
    static bool Include(int v) => v != 0;
    static int Fold(double value)
    {
        long bits = BitConverter.DoubleToInt64Bits(value);
        return unchecked((int)bits ^ (int)(bits >> 32) ^ trace);
    }

    static int Fail(int v)
    {
        Record(4);
        if (v == 2) throw new ArgumentException();
        return v;
    }

    static long Limit(int v)
    {
        Record(4);
        return v == 1 ? long.MaxValue : v == 2 ? 1 : -1;
    }

    // An early conversion to Double would lose the middle operand.
    static long Cancel(int v)
    {
        Record(4);
        return v == 1 ? 1L << 60 : v == 2 ? 3L : -(1L << 60);
    }

    static long Negative(int v)
    {
        Record(4);
        return v == 1 ? long.MinValue : v == 2 ? -1 : 1;
    }
"""


def source():
    methods = {}
    values = """var items = new List<int>();
        items.Add(x);
        items.Add(x);
        items.Add(1);
        trace = 0;
        """
    for width, tag, score in (("Int", "int", "Score"), ("Long", "long", "Wide")):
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
        var query = items.Where(new Func<int, bool>(Include)).Select(new Func<int, int>(Score));
        return Fold(query.Average({fn}));"""
        methods[width + "Cursor"] = f"""trace = 0;
        return Fold(Enumerable.Average(new Numbers(0), {fn}));"""
        methods[width + "Empty"] = f"""trace = 0;
        try {{ return Fold(new List<int>().Average({fn})); }}
        catch (InvalidOperationException e) {{ return e.HResult ^ trace; }}"""
        methods[width + "Source"] = f"""try {{ return Fold(Enumerable.Average((int[])null, {fn})); }}
        catch (ArgumentNullException e) {{ return e.ParamName == "source" ? 1 : 2; }}"""
        methods[width + "Null"] = f"""try {{ return Fold(Enumerable.Average((int[])null, (Func<int, {tag}>)null)); }}
        catch (ArgumentNullException e) {{ return e.ParamName == "source" ? 3 : 4; }}"""
        methods[width + "Selector"] = f"""try {{ return Fold(new int[0].Average((Func<int, {tag}>)null)); }}
        catch (ArgumentNullException e) {{ return e.ParamName == "selector" ? 5 : 6; }}"""

    methods["IntMutate"] = values + """
        int calls = 0;
        try { return Fold(items.Average(v => { ++calls; items.Add(x); GC.Collect(); return v; })); }
        catch (InvalidOperationException) { return calls ^ (items.Count << 16); }"""
    methods["LongClosure"] = values + """
        return Fold(items.Average(v => { Record(4); return ((long)v << 29) - x; }));"""
    methods["LongCancel"] = """trace = 0;
        return Fold(Enumerable.Average(new Numbers(0), new Func<int, long>(Cancel)));"""
    methods["LongDispose"] = """trace = 0;
        try { return Fold(Enumerable.Average(new Numbers(2), new Func<int, long>(Wide))); }
        catch (InvalidOperationException) { return ~trace; }"""
    for case, mode in (("Fault", 0), ("Masked", 2)):
        methods["Int" + case] = f"""trace = 0;
        try {{ return Fold(Enumerable.Average(new Numbers({mode}), new Func<int, int>(Fail))); }}
        catch (ArgumentException) {{ return trace; }}
        catch (InvalidOperationException) {{ return ~trace; }}"""
    for case, fn in (("Overflow", "Limit"), ("Underflow", "Negative")):
        methods["Long" + case] = f"""trace = 0;
        try {{ return Fold(Enumerable.Average(new Numbers(0), new Func<int, long>({fn}))); }}
        catch (OverflowException) {{ return trace; }}"""
    methods["WrongWidth"] = """return Fold(Enumerable.Average(new Wrong(), new Func<int, int>(Score)));"""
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
    dll = build(out / "caller", "IntegerAverage", code,
                "<OutputType>Exe</OutputType><LangVersion>14</LangVersion></PropertyGroup>")
    data = oracle(out, "default", dll, names, fx / "System.Linq.dll")
    return dll, {key: values for key, values in data.items() if key not in PROBES}



# Public MethodDef and closed helper MethodSpec for each selector width.
SITES = {"Int": ("0600002E", "2B00001A"), "Long": ("0600002F", "2B00001B")}
TARGETS = {"System.Linq.Enumerable::Average"}


def average_steps(body, name, width, case, dll, totals, *, source, concrete, dispose_throws):
    steps = iter(body.children)

    def step(site, token, target, definition, event="return"):
        item = next(steps, None)
        require(item is not None and item.row[3:7] == ("IL_" + site, token, target, definition) and
                (item.outcome if isinstance(item, LinkedFrame) else item.event) == event, name + " site " + site)
        return item

    def create_checked(site, token, floating=False):
        conversion = step(site, token, CORE, "06001295" if floating else "06001742")
        expected = [("IL_0005", "06000A81", CORE, "06000A81"),
                    ("IL_000F", "06000A81", CORE, "06000A81"),
                    ("IL_0014", "06000B35", CORE, "06000B35")]
        # The Int64 identity case returns after the type check. Cross-type
        # conversions execute different TryConvertFrom helpers in CoreLib.
        if floating:
            expected.append(("IL_002C", "2B000274", CORE, "060012A9"))
        elif width == "Int":
            expected.append(("IL_002C", "2B000304", CORE, "0600175C"))
        require([child.row[3:7] for child in conversion.children] == expected and
                all(isinstance(child, LinkedFrame) and child.outcome == "return"
                    for child in conversion.children), name + " checked conversion " + site)

    def callback(label, throws=False):
        first, last = next(steps), next(steps)
        require(first.row == last.row and first.row[5] == dll and first.event == "callback" and
                last.event == ("callback-unwind" if throws else "callback-return") and
                first.row[7].endswith(label), name + " callback " + label)
        totals["callbacks"] += 1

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
                         slot == 3 and dispose_throws)

    return steps, step, create_checked, callback, cursor


def check_body(frame, name, x, dll, totals):
    width = "Int" if name.startswith("Int") else "Long"
    case = name[len(width):]
    entry, spec = SITES[width]
    require(frame.row[:2] == ("SumCases::" + name, dll) and frame.row[4].startswith("2B") and
            frame.row[5:] == (LINQ, entry, "System.Linq.Enumerable::Average"), name + " entry")
    body, = frame.children
    require(isinstance(body, LinkedFrame) and body.row[3:7] == ("IL_0002", spec, LINQ, "06000033") and
            body.outcome == frame.outcome, name + " closed helper")
    null = case in ("Null", "Source", "Selector")
    empty = case == "Empty"
    fault = case in ("Fault", "Masked")
    overflow = case in ("Overflow", "Underflow")
    fail = null or empty or fault or overflow or case in ("Mutate", "Dispose")
    require(frame.outcome == ("unwind" if fail else "return"), name + " exit")
    totals[entry] += 1
    steps, step, create_checked, callback, cursor = average_steps(
        body, name, width, case, dll, totals,
        source=case in ("Cursor", "Fault", "Masked", "Cancel", "Dispose") or overflow,
        concrete=case in ("List", "Interface", "Mutate", "Closure"),
        dispose_throws=case in ("Masked", "Dispose"))

    if null:
        step("000F" if case == "Selector" else "0005", "06000555", LINQ, "06000555", "unwind")
        require(next(steps, None) is None, name + " enumerated null source")
        return

    cursor(0, "0015")
    count = {"Empty": 0, "Mutate": 1, "Single": 1}.get(case, 3)
    if fault or overflow:
        count = 2
    if case == "Deferred" and x == 0:
        count = 1
    for i in range(count):
        cursor(1, "006F" if i else "001C")
        cursor(2, "0048" if i else "002A")
        step("004D" if i else "002F", "0A000068", CORE, "06001322", "service")
        if fault:
            label = "SumCases::Fail"
        elif overflow:
            label = "SumCases::Limit" if case == "Overflow" else "SumCases::Negative"
        elif case == "Cancel":
            label = "SumCases::Cancel"
        elif case in ("Mutate", "Closure"):
            label = f"::<{name}>b__0"
        else:
            label = "SumCases::Wide" if width == "Long" else "SumCases::Score"
        callback(label, fault and i == 1)
        if fault and i == 1:
            break
        # The constrained. prefix owns the site for each generic math call.
        create_checked("0052" if i else "0034", "2B000011")
        totals["to_i8"] += 1
        if i:
            add = step("005D", "0A000069", CORE, "06001711", "unwind" if overflow else "return")
            totals["checked_add"] += 1
            if overflow:
                event, = add.children
                require(event.event == "throw" and event.row[1:4] == (CORE, "06001711", "IL_0002"),
                        name + " checked addition")
                totals["overflow"] += 1

    if not fault and not overflow:
        cursor(1, "001C" if empty else "006F", case == "Mutate")
    if empty:
        step("0023", "06000559", LINQ, "06000559", "unwind")
    if not fail or case == "Dispose":
        create_checked("0077", "2B00001F", True)
        create_checked("0083", "2B000020", True)
        divide = step("008E", "0A00006B", CORE, "0600124A")
        require(not divide.children, name + " unexpected division service")
        totals["to_double"] += 2
        totals["divisions"] += 1
    cursor(3, "00A0")
    totals["disposals"] += 1
    require(next(steps, None) is None, name + " extra steps")


def validate(data, dispatch, managed, dll, *, inspect=check_body):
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
        inspect(frame, name, x, dll, totals)
    return dict(totals)


def run_cases(out, fx, hosts, *, fixture=prepare, inspect=check_body, nullable=False):
    images = dependencies(fx)
    dll, data = fixture(out, fx)
    wrong = {"WrongWidth": data.pop("WrongWidth")}
    files = [dll, *images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    hashes = {str(path): digest(path) for path in files}

    result, paths = hosts_run(out / "loaded", hosts, dll, images, data)
    verify_host(result, data)
    totals = validate(data, *map(read_rows, paths), digest(dll), inspect=inspect)

    rejected, paths = hosts_run(out / "wrong-width", hosts, dll, images, wrong)
    verify_host(rejected, wrong, wrong)
    require(all(not read_rows(path) for path in paths), "wrong iterator reached a method body")

    subset = {k: data[k] for k in ("IntList", "IntSingle", "IntCursor", "LongList", "LongCursor", "LongOverflow")}
    no_core = [image for image in images if image.name != "System.Private.CoreLib.dll"]
    missing, paths = hosts_run(out / "no-core", hosts, dll, no_core, subset)
    verify_host(missing, subset, subset, 5)
    require(all(not read_rows(path) for path in paths), "executed without CoreLib")
    no_linq = [image for image in images if image.name != "System.Linq.dll"]
    legacy, paths = hosts_run(out / "no-linq", hosts, dll, no_linq, subset)
    verify_host(legacy, subset, ("IntCursor", "LongCursor", "LongOverflow"))
    require(not any(row[5] == LINQ for row in read_rows(paths[1])), "missing LINQ entered an IL body")
    operations = [row[3] for row in read_rows(paths[0]) if row[2] == "1002F"]
    expected = ("00000059",) * 3 if nullable else ("00000022", "00000022", "00000059")
    require(operations == [op for op in expected for _ in INPUTS], "changed prior path without LINQ")
    require(hashes == {str(path): digest(path) for path in files}, "changed build or fixture")
    summary = {"rows": len(data) * len(INPUTS), "loaded": totals, "sha256": hashes}
    (out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print("PASS", summary["rows"], "nullable" if nullable else "integer", "Average selector rows", totals)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    run_cases(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())


if __name__ == "__main__":
    main()
