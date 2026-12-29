"""Exercise the original public LINQ count and non-enumerating count probe."""
import argparse
from collections import Counter
from pathlib import Path

from element_at_collection import callback, collection
from element_at_index import check_linq_error, child
from element_at_user_list import user_list
from linked_events import LinkedFrame, parse_events
from migration import require
from single_predicate import prepare as compile_cases
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, dependencies, hosts_run, read_rows, verify_host


CURSOR = """
sealed class Cursor : IEnumerable<int>, IEnumerator<int>
{
    public int Limit, Fault, Opens, Moves, Closes;
    public int Count => -900;
    public IEnumerator<int> GetEnumerator()
    {
        ++Opens;
        if (Fault == 1) throw new FormatException();
        return this;
    }
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    public bool MoveNext()
    {
        ++Moves;
        GC.Collect();
        if ((Fault == 2 || Fault == 4) && Moves == 2) throw new FormatException();
        return Moves <= Limit;
    }
    public int Current => throw new NotSupportedException();
    object IEnumerator.Current => Current;
    public void Dispose()
    {
        ++Closes;
        if (Fault == 3 || Fault == 4) throw new ArgumentException();
    }
    public void Reset() => throw new NotSupportedException();
}
"""


# A getter is independently callable even when no concrete enumerator can be derived.
def bare_collection():
    text = collection("Separate").split("sealed class Iterator")[0].replace("Separate", "Bare")
    text = text.replace("Value, Actual, Reported, Fault;", "Actual, Reported, Fault;")
    text = text.replace("Counts, Opens, Moves, Reads, Closes;", "Counts, Opens;")
    return text.replace("return new Iterator(this);", "throw new NotSupportedException();")


SOURCES = {
    "Bare": ("var q = new Bare(); q.Reported = x;", "q.Counts + 10 * q.Opens"),
    "GetterFault": ("var q = new Bare(); q.Reported = x; q.Fault = 1;", "q.Counts + 10 * q.Opens"),
    "Combined": ("var q = new Combined(); q.Value = x; q.Actual = 2; q.Fault = 0; q.Reported = x;",
                 "q.Counts + 10 * q.Opens"),
    "Separate": ("var q = new Separate(); q.Value = x; q.Actual = 1; q.Fault = 0; q.Reported = x;",
                 "q.Counts + 10 * q.Opens"),
    "List": ("var q = new Explicit(); q.Seed = 5; q.Later = 11; q.First = x;",
             "q.Counts + 10 * q.Items + 100 * q.Opens"),
    "ListFault": ("var q = new Explicit(); q.First = x; q.Fault = 1;", "q.Counts + 10 * q.Items"),
    "Array": ("var q = new int[x & 3];", "0"),
    "BuiltIn": ("var q = new List<int>(); q.Add(x); q.Add(9);", "0"),
    "Null": ("IEnumerable<int> q = null;", "0"),
}
CURSORS = {"Empty": (0, 0), "Walk": (4, 0), "OpenFault": (3, 1), "MoveFault": (3, 2), "CloseFault": (3, 3),
           "ReplaceFault": (3, 4)}
for case, (length, fault) in CURSORS.items():
    SOURCES[case] = (f"var q = new Cursor(); q.Limit = {length}; q.Fault = {fault};",
                     "q.Opens + 10 * q.Moves + 100 * q.Closes")


def source():
    methods = {}
    for prefix in ("Count", "Probe"):
        for case, (setup, effects) in SOURCES.items():
            expression = ("q.TryGetNonEnumeratedCount(out n) ? n + 55 : n - 91"
                          if prefix == "Probe" else "q.Count()")
            methods[prefix + case] = f"""
    public static int {prefix + case}(int x)
    {{
        {setup}
        int n = 807;
        int result;
        try {{ result = unchecked({expression}); }}
        catch (ArgumentNullException e) {{ result = e.ParamName == "source" ? n + 23 : -14; }}
        catch (FormatException) {{ result = n - 17; }}
        catch (ArgumentException) {{ result = n + 42; }}
        catch (Exception) {{ return -77; }}
        return unchecked(result + 10000 * ({effects}));
    }}"""
    methods["ProbeField"] = """
    public static int ProbeField(int x)
    {
        var q = new Bare();
        q.Reported = x;
        q.Actual = 71;
        bool known = q.TryGetNonEnumeratedCount(out q.Actual);
        GC.Collect();
        return unchecked((known ? q.Actual : -49) + q.Counts * 1000);
    }"""
    methods["ProbeArraySlot"] = """
    public static int ProbeArraySlot(int x)
    {
        var q = new Explicit();
        q.First = x;
        var a = new int[2];
        a[0] = 31;
        a[1] = 17;
        bool known = q.TryGetNonEnumeratedCount(out a[1]);
        return unchecked((known ? a[1] : -49) + a[0] + q.Counts * 1000);
    }"""
    text, names = caller(methods)
    classes = bare_collection() + collection("Combined") + collection("Separate") + user_list("Explicit") + CURSOR
    return "using System.Collections;\nusing System.Collections.Generic;\n" + text + classes, names


def prepare(out):
    return compile_cases(out, source, "SequenceCount")


SERVICES = {
    "GetEnumerator": ("IL_0041", "0A000043", "0600A411"),
    "MoveNext": ("IL_0050", "0A000026", "0600A147"),
    "Dispose": ("IL_0062", "0A000027", "060015A4"),
}
OWNERS = {"GetterFault": "Bare", "List": "Explicit", "ListFault": "Explicit",
          "Field": "Bare", "ArraySlot": "Explicit"}


def check_walk(frame, case, probe, dll, totals):
    length, fault = CURSORS[case]
    if probe:
        require(not frame.children and frame.outcome == "return", frame.row[0] + " probe touched cursor")
        totals["unknown"] += 1
        return
    steps = [("GetEnumerator", fault == 1)]
    if fault != 1:
        failed = fault in (2, 4)
        steps.extend(("MoveNext", failed and i == 1) for i in range(2 if failed else length + 1))
        steps.append(("Dispose", fault in (3, 4)))
    require(len(frame.children) == 3 * len(steps) and frame.outcome == ("unwind" if fault else "return"),
            frame.row[0] + " cursor work or outcome")
    for i, (action, failed) in enumerate(steps):
        callback(frame, 3 * i, SERVICES[action], "Cursor::" + action, dll, failed)
        totals[action] += 1


def check_count(frame, case, probe, dll, totals):
    name = frame.row[0]
    if case in CURSORS:
        check_walk(frame, case, probe, dll, totals)
        return
    if case == "Null":
        require(frame.outcome == "unwind" and len(frame.children) == 1, name + " null source")
        check_linq_error(child(frame, 0, "IL_0005", "06000555", LINQ, "06000555", True), True)
        totals["null"] += 1
        return
    site = "IL_0016" if probe else "IL_0015"
    if case in ("Array", "BuiltIn"):
        require(len(frame.children) == 1 and frame.outcome == "return", name + " collection work")
        getter = child(frame, 0, site, "0A000048", CORE, "06000311" if case == "Array" else "0600A445")
        operations = [(e.event, *e.row[3:7]) for e in getter.events()][1:-1]
        cast = [("service", "IL_0001", "2B00008F", CORE, "06008361")]
        require(operations == (cast if case == "Array" else []), name + " count getter")
        totals["framework"] += 1
        return
    owner = OWNERS.get(case, case)
    prefix = "System.Collections.Generic.ICollection<System.Int32>." if owner == "Explicit" else ""
    fault = case in ("GetterFault", "ListFault")
    require(len(frame.children) == 3 and frame.outcome == ("unwind" if fault else "return"),
            name + " user Count work or outcome")
    callback(frame, 0, (site, "0A000048", "0600A3F9"), owner + "::" + prefix + "get_Count", dll, fault)
    totals["getter"] += 1
    totals["getter_unwind"] += fault


def validate(data, dispatch, managed, dll):
    require(not any(r[2] == "1002F" for r in dispatch), "legacy sequence operation")
    roots = list(parse_events(managed))
    require(all(isinstance(f, LinkedFrame) and (f.row[5] == LINQ or
                (f.row[5] == CORE and f.row[6] in ("0600A450", "06000989"))) for f in roots),
            "unexpected call outside count")
    frames = [f for f in roots if f.row[5] == LINQ]
    members = {f.row[4]: f.row[6] for f in frames}
    require(len(frames) == len(data) * len(INPUTS) and len(members) == 2 and
            all(f.row[1] == dll and f.row[4].startswith("2B") and members[f.row[4]] == f.row[6] for f in frames),
            "count MethodSpec identity")
    calls = [(r[4], r[5], r[1], r[3]) for r in dispatch if r[2] == "28" and r[3] in members]
    exits = [(r[4], r[5], r[1], r[3], r[2]) for r in dispatch if r[2] in ("20000", "20001") and
             r[0] in ("System.Linq.Enumerable::Count", "System.Linq.Enumerable::TryGetNonEnumeratedCount")]
    require(calls == [(f.row[0], f.row[2], f.row[3], f.row[4]) for f in frames], "count entries")
    require(exits == [(f.row[0], f.row[2], f.row[3], f.row[6], "20000" if f.outcome == "return" else "20001")
                      for f in frames], "count exits")
    pending = iter(frames)
    totals = Counter()
    for name in data:
        probe = name.startswith("Probe")
        for _ in INPUTS:
            frame = next(pending)
            require(frame.row[0] == "SumCases::" + name and frame.row[6] == ("0600004C" if probe else "0600004A"),
                    name + " wrong count overload")
            check_count(frame, name[5:], probe, dll, totals)
    return dict(totals)


def unsupported():
    text, names = source()
    text = text.replace("class Bare : ICollection<int>", "class Bare : ICollection<int>, IExtra")
    text = text.replace("sealed class Explicit", "class Explicit")
    return text + "\ninterface IExtra {}\n", names


def check_rejected(out, fx, hosts):
    dll, names = compile_cases(out, unsupported, "SequenceCountUnverified")
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {k: reference[k] for k in ("CountBare", "ProbeBare", "CountList", "ProbeList")}
    result, paths = hosts_run(out / "loaded", hosts, dll, dependencies(fx), data)
    verify_host(result, data, data)
    require(not any(map(read_rows, paths)), "unverified collection executed")
    print("PASS extra interface and unsealed list refused", len(data) * len(INPUTS))



def check(out, fx, hosts):
    dll, names = prepare(out)
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {k: v for k, v in reference.items() if k not in PROBES}
    result, paths = hosts_run(out / "loaded", hosts, dll, dependencies(fx), data)
    verify_host(result, data)
    print("PASS sequence count", len(data) * len(INPUTS), validate(data, *map(read_rows, paths), digest(dll)))
    check_rejected(out / "unsupported", fx, hosts)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ("runtime", "hosts", "out"):
        parser.add_argument("--" + argument, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
