"""Check Single reentry, List mutations and observable user cleanup in both hosts."""
import argparse
from pathlib import Path

from migration import require
from single_predicate import ROOTS, prepare
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import LINQ, dependencies, hosts_run, read_rows, verify_host
from linked_events import parse_events


CURSOR = """
sealed class Cursor : IEnumerable<int>, IEnumerator<int>
{
    readonly int first;
    public int Opens, Moves, Reads, Closes;
    public bool Replace;

    public Cursor(int x) => first = x;
    public IEnumerator<int> GetEnumerator() { ++Opens; return this; }
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    public bool MoveNext() => ++Moves <= 4;
    public int Current { get { ++Reads; return Moves == 1 ? first : Moves; } }
    object IEnumerator.Current => Current;
    public void Reset() => throw new NotSupportedException();
    public void Dispose()
    {
        ++Closes;
        if (Replace) throw new ArgumentException();
    }
}
"""
STEPS = {
    "Complete": "Single(n => ++count == 1)",
    "Default": "SingleOrDefault(n => ++count == 8, x)",
    "Multiple": "Single(n => ++count <= 2)",
    "Missing": "Single(n => ++count == 8)",
    "Callback": "Single(n => { if (++count == 3) throw new FormatException(); return count == 1; })",
}


def source():
    methods = {
        "Nested": """var a = new int[3]; a[0] = 9; a[1] = x;
        int count = 0;
        Func<int, bool> match = n => n == 9;
        var value = a.Single(n => {
            ++count;
            GC.Collect();
            return a.SingleOrDefault(match, -2) == 9 && count == 2;
        });
        return unchecked(count * 100 + value);""",
        "Query": """var a = new List<int> { 6, x, 9 };
        int count = 0;
        var q = a.Where(n => { ++count; return n != 6; }).Select(n => n);
        var value = q.SingleOrDefault(n => n != 9, -2);
        return unchecked(count * 100 + value);""",
        "QueryMutate": """var a = new List<int> { 5, 6, 7 };
        var q = a.Select(n => n);
        int count = 0;
        try { q.Single(n => { ++count; a.Add(x); GC.Collect(); return true; }); return -9; }
        catch (InvalidOperationException e) { return e.Message.Length * 100 + count; }""",
        "QueryStop": """var a = new List<int> { 5, 6, 7 };
        var q = a.Where(n => n > 1);
        int count = 0;
        try { q.Single(n => { if (++count == 2) { a.Add(x); GC.Collect(); } return true; }); return -3; }
        catch (InvalidOperationException e) { return e.Message.Length * 100 + count; }""",
        "Legacy": """var a = new int[1]; a[0] = x;
        return unchecked(a.Single() + a.SingleOrDefault() + a.SingleOrDefault(7));""",
    }
    counts = "source.Opens * 1000 + source.Moves * 100 + source.Reads * 10 + source.Closes"
    for case, stmt in STEPS.items():
        for replace in (False, True):
            setup = f"var source = new Cursor(x); source.Replace = {str(replace).lower()}; int count = 0;"
            error = "FormatException" if case == "Callback" else "InvalidOperationException"
            if replace or case not in ("Complete", "Default"):
                # The duplicate and callback filters must see a live cursor.
                # A no-match fault is raised later by the outer wrapper.
                closed = int(replace or case == "Missing")
                expected = "ArgumentException" if replace else error
                body = f"""try {{ source.{stmt}; return -10; }}
        catch ({expected}) when (source.Closes == {closed}) {{ return {counts}; }}
        catch (Exception) {{ return -98; }}"""
            else:
                body = f"var value = source.{stmt}; return unchecked(value + {counts});"
            methods[case + ("Replace" if replace else "")] = setup + "\n        " + body
    text, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    return "using System.Collections;\nusing System.Collections.Generic;\n" + text + CURSOR, names


def check_cursor(name, case, events, dll):
    calls = 2 if case == "Multiple" else 3 if case == "Callback" else 4
    replace = name.endswith("Replace")
    # User methods include all four interface slots and the predicate.
    expected = [("GetEnumerator", "callback-return")]
    for i in range(calls):
        last = case == "Callback" and i == calls - 1
        expected.extend((("MoveNext", "callback-return"), ("get_Current", "callback-return"),
                         ("predicate", "callback-unwind" if last else "callback-return")))
    if calls == 4:
        expected.append(("MoveNext", "callback-return"))
    expected.append(("Dispose", "callback-unwind" if replace else "callback-return"))
    observed = []
    for r in events:
        if r[-1] not in ("callback-return", "callback-unwind"):
            continue
        require(r[5] == dll and r[1:3] == (LINQ, "06000105"), name + " callback identity")
        slot = "predicate" if ("<" + name + ">") in r[7] else r[7].removeprefix("Cursor::")
        observed.append((slot, r[-1]))
    require(observed == expected * len(INPUTS), name + " move, current, predicate and cleanup")
    faults = [r[6] for r in events if r[-1] == "throw" and r[5] == LINQ]
    wanted = ["06000558"] if case == "Multiple" else ["0600055A"] if case == "Missing" and not replace else []
    require(faults == wanted * len(INPUTS), name + " resource exception")


def validate(data, dispatch, managed, dll):
    list(parse_events(managed))
    require(not any(r[2] == "1002F" and r[3] in ("00000017", "0000001A") for r in dispatch),
            "legacy predicate operation")
    require(not any(r[0] == "SumCases::Legacy" and r[5:7] == (LINQ, "06000105") for r in managed),
            "non-predicate call reached predicate helper")
    count = 0
    for name in data:
        if name == "Legacy":
            continue
        events = [r for r in managed if r[0] == "SumCases::" + name]
        roots = [ROOTS["Explicit" if name == "Query" or name.startswith("Default") else "Single"]]
        if name == "Nested":
            roots.extend([ROOTS["Explicit"]] * 3)
        helpers = [r for r in events if r[6] == "06000105" and r[-1] == "enter"]
        require([r[2] for r in helpers] == roots * len(INPUTS) and
                all(r[3:6] == ("IL_0004", "2B0000C7", LINQ) for r in helpers), name + " helper entries")
        count += len(helpers)
        case = name.removesuffix("Replace")
        if case in STEPS:
            check_cursor(name, case, events, dll)
        elif name.startswith("Query"):
            moves = {"Query": ("060003A2", 3), "QueryMutate": ("060002C9", 2), "QueryStop": ("06000384", 2)}
            target, steps = moves[name]
            calls = [r[6] for r in events if r[2] == "06000105" and r[-1] == "enter" and
                     r[6] in (target, "060001CC")]
            require(calls == ([target] * steps + ["060001CC"]) * len(INPUTS), name + " projected disposal")
            failed = [r[6] for r in events if r[2] == "06000105" and r[-1] == "unwind"]
            wanted = {"Query": [], "QueryMutate": [target], "QueryStop": ["06000558"]}[name]
            require(failed == wanted * len(INPUTS), name + " version check or duplicate")
    return count


def check(out, fx, hosts):
    dll, names = prepare(out, source, "SingleCleanup")
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {name: values for name, values in reference.items() if name not in PROBES}
    images = dependencies(fx)
    result, traces = hosts_run(out / "loaded", hosts, dll, images, data)
    verify_host(result, data)
    stats = validate(data, *map(read_rows, traces), digest(dll))
    print("PASS Single cleanup", len(data) * len(INPUTS), "rows and", stats, "helper entries")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("runtime", "hosts", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
