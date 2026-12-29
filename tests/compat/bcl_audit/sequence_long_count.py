"""Trace both Int32-source LongCount overloads, user callbacks and cleanup."""
import argparse
from collections import Counter
from pathlib import Path

from element_at_collection import callback
from element_at_index import check_linq_error, child
from linked_events import LinkedEvent, LinkedFrame, parse_events
from migration import require
from single_predicate import prepare as compile_cases
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, dependencies, hosts_run, read_rows, verify_host


OWNER = """
sealed class @TYPE@ : @FACES@
{
    public int Seed, Limit, Fault, Counts, Opens, Moves, Reads, Calls, Closes;
    @COUNT@
    {
        get { ++Counts; throw new NotSupportedException(); }
    }
    public bool IsReadOnly => true;
    public void Add(int item) => throw new NotSupportedException();
    public void Clear() => throw new NotSupportedException();
    public bool Contains(int item) => throw new NotSupportedException();
    public void CopyTo(int[] a, int index) => throw new NotSupportedException();
    public bool Remove(int item) => throw new NotSupportedException();
    public bool Match(int value)
    {
        ++Calls;
        GC.Collect();
        if ((Fault == 6 || Fault == 7) && Calls == 2) throw new FormatException();
        return (value & 1) != 0;
    }
    public IEnumerator<int> GetEnumerator()
    {
        ++Opens;
        if (Fault == 1) throw new FormatException();
        return @OPEN@;
    }
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    @CURSOR@
}
"""
CURSOR = """
    public bool MoveNext()
    {
        ++q.Moves;
        if ((q.Fault == 2 || q.Fault == 5) && q.Moves == 2) throw new FormatException();
        return q.Moves <= q.Limit;
    }
    public int Current
    {
        get
        {
            ++q.Reads;
            GC.Collect();
            if (q.Fault == 3) throw new FormatException();
            return unchecked(q.Seed + 13 * q.Moves);
        }
    }
    object IEnumerator.Current => Current;
    public void Reset() => throw new NotSupportedException();
    public void Dispose()
    {
        ++q.Closes;
        if (q.Fault == 4 || q.Fault == 5 || q.Fault == 7) throw new ArgumentException();
    }
"""
ITERATOR = """
sealed class Iterator : IEnumerator<int>
{
    readonly Separate q;
    public Iterator(Separate source) => q = source;
    @CURSOR@
}
"""


def owner(kind):
    separate = kind == "Separate"
    faces = "ICollection<int>" + ("" if separate else ", IEnumerator<int>")
    count = "int ICollection<int>.Count" if kind == "Explicit" else "public int Count"
    text = OWNER.replace("@TYPE@", kind).replace("@FACES@", faces).replace("@COUNT@", count)
    text = text.replace("@OPEN@", "new Iterator(this)" if separate else "this")
    text = text.replace("@CURSOR@", "" if separate else CURSOR.replace("q.", ""))
    return text + (ITERATOR.replace("@CURSOR@", CURSOR) if separate else "")


CASES = {
    "Empty": ("Combined", 0, 0), "Walk": ("Combined", 5, 0), "Other": ("Separate", 3, 0),
    "Explicit": ("Explicit", 4, 0), "OpenFault": ("Separate", 5, 1),
    "MoveFault": ("Combined", 5, 2), "ReadFault": ("Separate", 5, 3),
    "CloseFault": ("Explicit", 3, 4), "ReplaceMove": ("Separate", 5, 5),
    "MatchFault": ("Combined", 4, 6), "ReplaceMatch": ("Separate", 4, 7),
}
BUILTINS = {
    "Array": "var q = new int[] { x, 3, 8 };",
    "List": "var q = new List<int>(); q.Add(x); q.Add(5); q.Add(8);",
    "EmptyList": "var q = new List<int>();",
    "View": "var a = new List<int>(); a.Add(x); a.Add(9); IList<int> q = a;",
    "Select": "var a = new int[] { x, 1, 8 }; var q = a.Select(n => ~n);",
    "Null": "IEnumerable<int> q = null;",
}


def source():
    methods = {}
    for prefix, use_filter in (("All", False), ("Match", True)):
        for case, (kind, length, fault) in CASES.items():
            name = prefix + case
            args = "q.Match" if use_filter else ""
            methods[name] = f"""
    public static int {name}(int x)
    {{
        var q = new {kind}();
        q.Seed = x;
        q.Limit = {length};
        q.Fault = {fault};
        int result;
        try {{ result = (int)q.LongCount({args}); }}
        catch (FormatException) when (q.Closes == 0) {{ result = -41; }}
        catch (ArgumentException) when (q.Closes == 1) {{ result = -42; }}
        catch (Exception) {{ return -71; }}
        return unchecked(result + 100 * q.Counts + 1000 * q.Opens + 10000 * q.Moves +
                         100000 * q.Reads + 1000000 * q.Calls + 10000000 * q.Closes);
    }}"""
        for case, setup in BUILTINS.items():
            name = prefix + case
            args = "n => (n & 1) != 0" if use_filter else ""
            methods[name] = f"""
    public static int {name}(int x)
    {{
        {setup}
        try {{ return (int)q.LongCount({args}); }}
        catch (ArgumentNullException e) {{ return e.ParamName == "source" ? 51 : -15; }}
    }}"""
    for name, setup, parameter in (("NullFilter", "new Separate()", "predicate"), ("BothNull", "null", "source")):
        decl = "var" if setup != "null" else "IEnumerable<int>"
        methods[name] = f"""
    public static int {name}(int x)
    {{
        {decl} q = {setup};
        try {{ return (int)q.LongCount(null); }}
        catch (ArgumentNullException e) {{ return e.ParamName == "{parameter}" ? 63 : -31; }}
    }}"""
    text, names = caller(methods)
    classes = "".join(owner(kind) for kind in ("Combined", "Separate", "Explicit"))
    return "using System.Collections;\nusing System.Collections.Generic;\n" + text + classes, names


def prepare(out):
    return compile_cases(out, source, "SequenceLongCount")


ALL = "0600004D"
MATCH = "0600004E"
OPEN = (("IL_000E", "IL_0018"), "0A000043", "0600A411")
MOVE = (("IL_001C", "IL_0036"), "0A000026", "0600A147")
READ = ((None, "IL_0021"), "0A000044", "0600A412")
INVOKE = ((None, "IL_0029"), "0A00004C", "06001322")
CLOSE = (("IL_002B", "IL_0043"), "0A000027", "060015A4")


def service(op, predicate):
    return op[0][predicate], op[1], op[2]


def check_cursor(frame, spec, predicate, dll, totals):
    kind, length, fault = spec
    iterator = "Iterator" if kind == "Separate" else kind
    offset = 0
    failed = False

    def call(op, owner, method, throws=False):
        nonlocal offset, failed
        require(offset + 3 <= len(frame.children), frame.row[0] + " missing " + method)
        callback(frame, offset, service(op, predicate), owner + "::" + method, dll, throws)
        offset += 3
        failed |= throws
        totals[method] += 1
        totals["failures"] += throws

    call(OPEN, kind, "GetEnumerator", fault == 1)
    if not failed:
        for index in range(length + 1):
            call(MOVE, iterator, "MoveNext", index == 1 and fault in (2, 5))
            if failed or index == length:
                break
            if predicate:
                call(READ, iterator, "get_Current", fault == 3)
                if failed:
                    break
                call(INVOKE, kind, "Match", index == 1 and fault in (6, 7))
                if failed:
                    break
        call(CLOSE, iterator, "Dispose", fault in (4, 5, 7))
    require(len(frame.children) == offset and frame.outcome == ("unwind" if failed else "return"),
            frame.row[0] + " wrong cleanup or callback count")


def check_lambda(frame, offset, site, dll, name, suffix):
    require(offset + 3 <= len(frame.children), name + " missing lambda")
    target = frame.children[offset + 1].row[7]
    require(target.startswith("SumCases+<>c::<" + name + ">b__") and target.endswith(suffix), name + " lambda")
    callback(frame, offset, site, target, dll, False)


def check_builtin(frame, case, predicate, dll, totals):
    name = frame.row[0].split("::")[1]
    length = {"EmptyList": 0, "View": 2}.get(case, 3)
    projection = case == "Select"
    concrete = case in ("List", "View")
    tokens = ("060001CD", "060002BA", "060001CA", "060001CC") if projection else (
        "0600A470", "0600A48F", "0600A490", "0600A48E")
    offset = 0

    def step(op):
        nonlocal offset
        site, operand, token = service(op, predicate)
        index = offset
        offset += 1
        if concrete or projection:
            actual = tokens[(OPEN, MOVE, READ, CLOSE).index(op)]
            return child(frame, index, site, operand, LINQ if projection else CORE, actual)
        require(index < len(frame.children), name + " missing service")
        event = frame.children[index]
        require(isinstance(event, LinkedEvent) and event.event == "service" and
                event.row[3:7] == (site, operand, CORE, token), name + " wrong service")

    step(OPEN)
    for _ in range(length):
        move = step(MOVE)
        if projection:
            require(len(move.children) == 3, name + " projection callback")
            check_lambda(move, 0, ("IL_0032", "0A000298", "06001322"), dll, name, "_0")
            totals["projection"] += 1
        if predicate:
            step(READ)
            check_lambda(frame, offset, service(INVOKE, True), dll, name, "_1" if projection else "_0")
            offset += 3
            totals["lambda"] += 1
    step(MOVE)
    step(CLOSE)
    require(offset == len(frame.children) and frame.outcome == "return", name + " wrong iterator path")


def validate(data, dispatch, managed, dll):
    require(not any(r[2] == "1002F" for r in dispatch), "legacy sequence operation")
    roots = list(parse_events(managed))
    require(all(isinstance(f, LinkedFrame) and ((f.row[5] == LINQ and f.row[6] in (ALL, MATCH, "060000F1")) or
                (f.row[5] == CORE and f.row[6] in ("0600A450", "06000989"))) for f in roots),
            "unexpected call outside LongCount")
    frames = [f for f in roots if f.row[5] == LINQ and f.row[6] in (ALL, MATCH)]
    members = {f.row[4]: f.row[6] for f in frames}
    require(len(frames) == len(data) * len(INPUTS) and len(members) == 2 and
            all(f.row[1] == dll and f.row[4].startswith("2B") and members[f.row[4]] == f.row[6] and
                f.row[7] == "System.Linq.Enumerable::LongCount" for f in frames), "LongCount MethodSpec identity")
    calls = [(r[4], r[5], r[1], r[3]) for r in dispatch if r[2] == "28" and r[3] in members]
    exits = [(r[4], r[5], r[1], r[3], r[2]) for r in dispatch if r[2] in ("20000", "20001") and
             r[0] == "System.Linq.Enumerable::LongCount"]
    require(calls == [(f.row[0], f.row[2], f.row[3], f.row[4]) for f in frames], "LongCount entries")
    require(exits == [(f.row[0], f.row[2], f.row[3], f.row[6], "20000" if f.outcome == "return" else "20001")
                      for f in frames], "LongCount exits")
    totals = Counter()
    pending = iter(frames)
    for name in data:
        predicate = not name.startswith("All")
        case = name[5:] if predicate else name[3:]
        for _ in INPUTS:
            frame = next(pending)
            require(frame.row[0] == "SumCases::" + name and frame.row[6] == (MATCH if predicate else ALL),
                    name + " wrong LongCount overload")
            if name in ("AllNull", "MatchNull", "NullFilter", "BothNull"):
                require(frame.outcome == "unwind" and len(frame.children) == 1, name + " null path")
                site = "IL_000F" if name == "NullFilter" else "IL_0005"
                check_linq_error(child(frame, 0, site, "06000555", LINQ, "06000555", True), True)
                totals["null"] += 1
            elif case in CASES:
                check_cursor(frame, CASES[case], predicate, dll, totals)
            else:
                check_builtin(frame, case, predicate, dll, totals)
    return dict(totals)


def unsupported():
    text, names = source()
    text = text.replace("sealed class Combined", "class Combined")
    text = text.replace("sealed class Iterator", "class Iterator")
    text = text.replace("class Explicit : ICollection<int>", "class Explicit : IExtra, ICollection<int>")
    return text + "\ninterface IExtra {}\n", names


def check_rejected(out, fx, hosts):
    dll, names = compile_cases(out, unsupported, "SequenceLongCountUnverified")
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    keys = ("AllWalk", "MatchWalk", "AllOther", "MatchOther", "AllExplicit", "MatchExplicit")
    data = {k: reference[k] for k in keys}
    result, paths = hosts_run(out / "loaded", hosts, dll, dependencies(fx), data)
    verify_host(result, data, data)
    require(not any(map(read_rows, paths)), "unverified collection executed")
    print("PASS unsealed source, unsealed iterator and extra interface refused", len(data) * len(INPUTS))


LIST = """
    public int IndexOf(int item) => throw new NotSupportedException();
    public void Insert(int index, int item) => throw new NotSupportedException();
    public void RemoveAt(int index) => throw new NotSupportedException();
    int IList<int>.this[int index]
    {
        get { ++Items; GC.Collect(); return unchecked(Seed + index); }
        set { throw new NotSupportedException(); }
    }
    public int Items;
"""


def mixed_source():
    methods = {}
    for prefix, kind, lookup in (("Items", "Explicit", "q.ElementAt(1)"), ("Size", "Separate", "q.Count()")):
        for suffix, filtered in (("Before", True), ("After", False)):
            first, second = lookup, "(int)q.LongCount(q.Match)" if filtered else "(int)q.LongCount()"
            if filtered:
                first, second = second, first
            item = " + 7 * q.Items" if prefix == "Items" else ""
            name = prefix + suffix
            methods[name] = f"""
    public static int {name}(int x)
    {{
        var q = new {kind}();
        q.Seed = x;
        q.Limit = 3;
        q.Fault = 0;
        int first = {first};
        int second = {second};
        return unchecked(first + 13 * second + 100 * q.Counts + 1000 * q.Opens + 10000 * q.Moves +
                         100000 * q.Reads + 1000000 * q.Calls + 10000000 * q.Closes{item});
    }}"""
    text, names = caller(methods)
    classes = owner("Explicit").replace(" : ICollection<int>", " : IList<int>")
    classes = classes.replace("    public bool IsReadOnly", LIST + "    public bool IsReadOnly") + owner("Separate")
    classes = classes.replace("++Counts; throw new NotSupportedException();", "++Counts; GC.Collect(); return Limit;")
    return "using System.Collections;\nusing System.Collections.Generic;\n" + text + classes, names


def check_mixed(out, fx, hosts):
    dll, names = compile_cases(out, mixed_source, "SequenceLongCountMixed")
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {k: v for k, v in reference.items() if k not in PROBES}
    result, paths = hosts_run(out / "loaded", hosts, dll, dependencies(fx), data)
    verify_host(result, data)
    dispatch, managed = map(read_rows, paths)
    require(not any(r[2] == "1002F" for r in dispatch), "legacy mixed terminal")
    roots = list(parse_events(managed))
    require(len(roots) == len(data) * len(INPUTS) * 2, "wrong mixed terminal count")
    pending = iter(roots)
    sha = digest(dll)
    for name in data:
        predicate = name.endswith("Before")
        item = name.startswith("Items")
        kind = "Explicit" if item else "Separate"
        for _ in INPUTS:
            first, second = next(pending), next(pending)
            require(all(isinstance(f, LinkedFrame) and f.row[0] == "SumCases::" + name and f.row[1] == sha and
                        f.row[5] == LINQ and f.outcome == "return" for f in (first, second)), name + " mixed roots")
            frame, other = (first, second) if predicate else (second, first)
            require(frame.row[6] == (MATCH if predicate else ALL) and
                    other.row[7].endswith("::ElementAt" if item else "::Count"), name + " mixed overloads")
            getters = [e.row[7] for e in other.events() if e.event == "callback"]
            require(len(getters) == 1 and getters[0].startswith(kind + "::") and
                    getters[0].endswith("get_Item" if item else "get_Count"), name + " wrong getter")
            check_cursor(frame, (kind, 3, 0), predicate, sha, Counter())
    print("PASS mixed count, indexer and enumerator", len(data) * len(INPUTS))


def check(out, fx, hosts):
    dll, names = prepare(out)
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {k: v for k, v in reference.items() if k not in PROBES}
    result, paths = hosts_run(out / "loaded", hosts, dll, dependencies(fx), data)
    verify_host(result, data)
    print("PASS sequence LongCount", len(data) * len(INPUTS), validate(data, *map(read_rows, paths), digest(dll)))
    check_rejected(out / "unsupported", fx, hosts)
    check_mixed(out / "mixed", fx, hosts)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ("runtime", "hosts", "out"):
        parser.add_argument("--" + argument, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
