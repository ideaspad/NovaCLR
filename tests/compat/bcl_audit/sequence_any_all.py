"""Verify the original Enumerable.Any and All graphs on collections and unknown-length cursors."""
import argparse
from collections import Counter
from pathlib import Path

from element_at_collection import callback
from element_at_index import check_linq_error, child
from linked_events import LinkedEvent, LinkedFrame, parse_events
from migration import require
from sequence_long_count import owner
from single_predicate import prepare as compile_cases
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, dependencies, hosts_run, read_rows, verify_host


ANY, SOME, ALL = "0600001D", "0600001E", "0600001F"
# Receiver type, declared count or actual length, decisive predicate call and failure point.
CASES = {
    "Any": {
        "Empty": ("Combined", 0, 0, 1), "Positive": ("Separate", 4, 0, 1),
        "Negative": ("Explicit", -1, 0, 2), "Minimum": ("Explicit", -2147483648, 0, 1),
        "CountFault": ("Separate", 2, 0, 8), "Stream": ("Stream", 5, 0, 2),
        "Done": ("Stream", 0, 0, 3), "OpenFault": ("Stream", 5, 0, 1),
        "MoveFault": ("Stream", 4, 0, 9), "DisposeFault": ("Stream", 1, 0, 4),
        "Replace": ("Stream", 1, 0, 10),
    },
    "Predicate": {
        "Empty": ("Separate", 0, 0, 8), "First": ("Explicit", 6, 1, 2),
        "Second": ("Separate", 5, 2, 8), "Last": ("Stream", 3, 3, 0),
        "Full": ("Combined", 4, 0, 8), "OpenFault": ("Separate", 2, 0, 1),
        "MoveFault": ("Explicit", 3, 0, 2), "ReadFault": ("Separate", 4, 0, 3),
        "MatchFault": ("Stream", 3, 0, 6), "DisposeFault": ("Separate", 4, 1, 4),
        "ReplaceMove": ("Explicit", 4, 0, 5), "ReplaceMatch": ("Separate", 4, 0, 7),
    },
}
BUILTINS = {
    "Array": "var q = new int[] { x, 3, 8 };",
    "List": "var q = new List<int>(); q.Add(x); q.Add(5); q.Add(8);",
    "View": "var a = new List<int>(); a.Add(x); IList<int> q = a;",
    "EmptyList": "var q = new List<int>();",
    "Null": "IEnumerable<int> q = null;",
}


def receiver(kind):
    text = owner("Separate" if kind == "Stream" else kind)
    if kind == "Stream":
        text = text.replace("Separate", "Stream").replace("Iterator", "StreamCursor")
        text = text.replace("ICollection<int>", "IEnumerable<int>")
    text = text.replace("public int Seed,", "public int Stop, Sense, Observed, Seed,")
    text = text.replace("++Counts; throw new NotSupportedException();",
                        "++Counts; GC.Collect(); if (Fault == 8) throw new FormatException(); return Limit;")
    text = text.replace("return (value & 1) != 0;",
                        "Observed = value; return Sense == 0 ? Calls == Stop : Calls != Stop;")
    text = text.replace("++q.Moves;", "++q.Moves; if (q.Fault >= 9) throw new FormatException();")
    return text.replace("q.Fault == 4 ||", "q.Fault == 10 || q.Fault == 4 ||")


def source():
    methods = {}
    for prefix in ("Any", "Some", "All"):
        op = "All" if prefix == "All" else "Any"
        args = "" if prefix == "Any" else "q.Match"
        for case, (kind, length, stop, fault) in CASES["Any" if not args else "Predicate"].items():
            name = prefix + case
            methods[name] = f"""
    public static int {name}(int x)
    {{
        var q = new {kind}();
        q.Seed = x;
        q.Limit = {length};
        q.Stop = {stop};
        q.Sense = {int(op == "All")};
        q.Fault = {fault};
        int result;
        try {{ result = q.{op}({args}) ? 1 : 0; }}
        catch (FormatException) when (q.Closes == 0) {{ result = -41; }}
        catch (ArgumentException) when (q.Closes == 1) {{ result = -42; }}
        catch (Exception) {{ return -71; }}
        return unchecked(result + 100 * q.Counts + 1000 * q.Opens + 10000 * q.Moves +
                         100000 * q.Reads + 1000000 * q.Calls + 10000000 * q.Closes + q.Observed * 13);
    }}"""
        for case, setup in BUILTINS.items():
            name = prefix + case
            arg = "n => (n & 1) != 0" if args else ""
            methods[name] = f"""
    public static int {name}(int x)
    {{
        {setup}
        try {{ return q.{op}({arg}) ? 1 : 0; }}
        catch (ArgumentNullException e) {{ return e.ParamName == "source" ? 51 : -15; }}
    }}"""
        if not args:
            continue
        for case, init, param in (("NoTest", "new Separate()", "predicate"), ("BothNull", "null", "source")):
            name = prefix + case
            decl = "var" if init != "null" else "IEnumerable<int>"
            methods[name] = f"""
    public static int {name}(int x)
    {{
        {decl} q = {init};
        try {{ return q.{op}(null) ? 1 : 0; }}
        catch (ArgumentNullException e) {{ return e.ParamName == "{param}" ? 63 : -31; }}
    }}"""
    code, names = caller(methods)
    classes = "".join(receiver(k) for k in ("Combined", "Separate", "Explicit", "Stream"))
    return "using System.Collections;\nusing System.Collections.Generic;\n" + code + classes, names


def prepare(out):
    return compile_cases(out, source, "SequenceAnyAll")


OPEN = ("0A000043", "0600A411")
MOVE = ("0A000026", "0600A147")
READ = ("0A000044", "0600A412")
INVOKE = ("0A00004C", "06001322")
CLOSE = ("0A000027", "060015A4")


def check_cursor(frame, spec, predicate, dll, totals):
    kind, length, stop, fault = spec
    iterator = {"Separate": "Iterator", "Stream": "StreamCursor"}.get(kind, kind)
    if not predicate and kind != "Stream":
        require(len(frame.children) == 3 and frame.outcome == ("unwind" if fault == 8 else "return"),
                frame.row[0] + " wrong collection fast path")
        explicit = "System.Collections.Generic.ICollection<System.Int32>." if kind == "Explicit" else ""
        callback(frame, 0, ("IL_0015", "0A000048", "0600A3F9"), kind + "::" + explicit + "get_Count", dll, fault == 8)
        totals["Count"] += 1
        return
    if predicate:
        child(frame, 0, "IL_0017", "2B000009", LINQ, "06000062")
    else:
        child(frame, 0, "IL_001E", "0600005D", LINQ, "0600005D")
    offset = 1
    failed = False

    def call(site, op, owner, method, throws=False):
        nonlocal offset, failed
        require(offset + 3 <= len(frame.children), frame.row[0] + " missing " + method)
        callback(frame, offset, (site, *op), owner + "::" + method, dll, throws)
        offset += 3
        failed |= throws
        totals[method] += 1
        totals["failures"] += throws

    call("IL_004E" if predicate else "IL_0064", OPEN, kind, "GetEnumerator", fault == 1)
    if not failed:
        if not predicate:
            call("IL_006B", MOVE, iterator, "MoveNext", fault in (9, 10))
        else:
            for index in range(1, length + 2):
                call("IL_0071", MOVE, iterator, "MoveNext", index == 2 and fault in (2, 5))
                if failed or index > length:
                    break
                call("IL_0059", READ, iterator, "get_Current", fault == 3)
                if failed:
                    break
                call("IL_0063", INVOKE, kind, "Match", index == 2 and fault in (6, 7))
                if failed or index == stop:
                    break
        call("IL_0080" if predicate else "IL_0078", CLOSE, iterator, "Dispose", fault in (4, 5, 7, 10))
    require(offset == len(frame.children) and frame.outcome == ("unwind" if failed else "return"),
            frame.row[0] + " wrong short circuit or cleanup")


def check_builtin(frame, case, token, x, dll, totals):
    name = frame.row[0].split("::")[1]
    require(frame.outcome == "return", name + " builtin failure")
    if token == ANY:
        require(len(frame.children) == 1, name + " unnecessary enumeration")
        child(frame, 0, "IL_0015", "0A000048", CORE, "06000311" if case == "Array" else "0600A445")
        totals["fast"] += 1
        return
    child(frame, 0, "IL_0017", "2B000009", LINQ, "06000062")
    values = {"Array": (x, 3, 8), "List": (x, 5, 8), "View": (x,), "EmptyList": ()}[case]
    offset = 1

    def service(site, operand, target):
        nonlocal offset
        require(offset < len(frame.children), name + " missing service")
        event = frame.children[offset]
        require(isinstance(event, LinkedEvent) and event.event == "service" and
                event.row[3:7] == (site, operand, CORE, target), name + " wrong span path")
        offset += 1

    for value in values:
        service("IL_0044", "0A000042", "06001CDA")
        service("IL_0027", "0A000040", "06001CD9")
        require(offset + 3 <= len(frame.children), name + " missing predicate")
        target = frame.children[offset + 1].row[7]
        require(target.startswith("SumCases+<>c::<" + name + ">b__"), name + " wrong predicate")
        callback(frame, offset, ("IL_0034", *INVOKE), target, dll, False)
        totals["span"] += 1
        offset += 3
        if bool(value & 1) == (token == SOME):
            break
    else:
        service("IL_0044", "0A000042", "06001CDA")
    require(offset == len(frame.children), name + " wrong predicate short circuit")


def validate(data, dispatch, managed, dll):
    require(not any(r[2] == "1002F" for r in dispatch), "legacy sequence operation")
    roots = list(parse_events(managed))
    require(all(isinstance(f, LinkedFrame) and ((f.row[5] == LINQ and f.row[6] in (ANY, SOME, ALL)) or
                (f.row[5] == CORE and f.row[6] in ("0600A450", "06000989"))) for f in roots),
            "unexpected call outside Any or All")
    frames = [f for f in roots if f.row[5] == LINQ]
    members = {f.row[4]: f.row[6] for f in frames}
    require(len(frames) == len(data) * len(INPUTS) and len(members) == 3 and
            all(f.row[1] == dll and f.row[4].startswith("2B") and members[f.row[4]] == f.row[6]
                for f in frames), "Any or All MethodSpec identity")
    calls = [(r[4], r[5], r[1], r[3]) for r in dispatch if r[2] == "28" and r[3] in members]
    exits = [(r[4], r[5], r[1], r[3], r[2]) for r in dispatch if r[2] in ("20000", "20001") and
             r[0] in ("System.Linq.Enumerable::Any", "System.Linq.Enumerable::All")]
    require(calls == [(f.row[0], f.row[2], f.row[3], f.row[4]) for f in frames], "terminal entries")
    require(exits == [(f.row[0], f.row[2], f.row[3], f.row[6], "20000" if f.outcome == "return" else "20001")
                      for f in frames], "terminal exits")
    totals = Counter()
    pending = iter(frames)
    for name in data:
        token = SOME if name.startswith("Some") else ALL if name.startswith("All") else ANY
        case = name[4:] if token == SOME else name[3:]
        method = "System.Linq.Enumerable::" + ("All" if token == ALL else "Any")
        for x in INPUTS:
            frame = next(pending)
            require(frame.row[0] == "SumCases::" + name and frame.row[6:] == (token, method), name + " wrong overload")
            if case in ("Null", "BothNull", "NoTest"):
                require(frame.outcome == "unwind" and len(frame.children) == 1, name + " null path")
                site = "IL_000F" if case == "NoTest" else "IL_0005"
                check_linq_error(child(frame, 0, site, "06000555", LINQ, "06000555", True), True)
                totals["null"] += 1
            elif case in BUILTINS:
                check_builtin(frame, case, token, x, dll, totals)
            else:
                spec = CASES["Any" if token == ANY else "Predicate"][case]
                check_cursor(frame, spec, token != ANY, dll, totals)
    return dict(totals)


def unsupported():
    text, names = source()
    text = text.replace("sealed class Combined", "class Combined")
    text = text.replace("sealed class Iterator", "class Iterator")
    text = text.replace("sealed class StreamCursor", "class StreamCursor")
    text = text.replace("class Explicit : ICollection<int>", "class Explicit : IExtra, ICollection<int>")
    return text + "\ninterface IExtra {}\n", names


def check_rejected(out, fx, hosts):
    dll, names = compile_cases(out, unsupported, "SequenceAnyAllUnverified")
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    keys = ("AnyEmpty", "AnyNegative", "AnyStream", "SomeFull", "SomeSecond", "AllFirst", "AllLast")
    data = {k: reference[k] for k in keys}
    result, paths = hosts_run(out / "loaded", hosts, dll, dependencies(fx), data)
    verify_host(result, data, data)
    require(not any(map(read_rows, paths)), "unverified collection executed")
    print("PASS unsealed source, unsealed iterator and extra interface refused", len(data) * len(INPUTS))


GENERATED = {
    "Range": "Enumerable.Range(x > 0 ? x - 1 : x, 2)",
    "Repeat": "Enumerable.Repeat(x, 3)",
    "EmptyRange": "Enumerable.Range(x, 0)",
    "EmptyRepeat": "Enumerable.Repeat(x, 0)",
    "LargeRange": "Enumerable.Range(1, int.MaxValue)",
    "LargeRepeat": "Enumerable.Repeat(x, int.MaxValue)",
}


def generators():
    methods = {name: f"""
    public static int {name}(int x) => {setup}.Any() ? 1 : 0;
""" for name, setup in GENERATED.items()}
    return caller(methods)


def check_generators(out, fx, hosts):
    dll, names = compile_cases(out, generators, "SequenceAnyGenerators")
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {k: v for k, v in reference.items() if k not in PROBES}
    result, paths = hosts_run(out / "loaded", hosts, dll, dependencies(fx), data)
    verify_host(result, data)
    dispatch, managed = map(read_rows, paths)
    require(not any(r[2] == "1002F" and r[3] not in ("0000002A", "0000002B") for r in dispatch),
            "legacy Any on a generated source")
    roots = list(parse_events(managed))
    require(len(roots) == len(data) * len(INPUTS), "wrong generated terminal count")
    sha = digest(dll)
    pending = iter(roots)
    for name in data:
        for _ in INPUTS:
            frame = next(pending)
            require(isinstance(frame, LinkedFrame) and frame.row[0] == "SumCases::" + name and
                    frame.row[1] == sha and frame.row[5:7] == (LINQ, ANY) and frame.outcome == "return" and
                    len(frame.children) == 1, name + " generated Any")
            image, token = (CORE, "06000311") if name.startswith("Empty") else (
                LINQ, "06000260" if name.endswith("Range") else "06000277")
            child(frame, 0, "IL_0015", "0A000048", image, token)
    print("PASS generated source count", len(data) * len(INPUTS))


def recovery_source():
    methods = {
        "AnyCountRetry": """
    public static int AnyCountRetry(int x)
    {
        var q = new Separate();
        q.Seed = x;
        q.Limit = 2;
        q.Fault = 8;
        int caught = 0;
        try { q.Any(); return -81; }
        catch (FormatException) when (q.Closes == 0) { caught = 1; }
        q.Fault = 0;
        int ok = q.Any() ? 1 : 0;
        return unchecked(ok + 10 * caught + 100 * q.Counts + 1000 * q.Opens + 10000000 * q.Closes);
    }""",
        "AnyStreamRetry": """
    public static int AnyStreamRetry(int x)
    {
        var q = new Stream();
        q.Seed = x;
        q.Limit = 3;
        q.Stop = 0;
        q.Sense = 0;
        q.Fault = 9;
        int caught = 0;
        try { q.Any(); return -82; }
        catch (FormatException) when (q.Closes == 0) { caught = 1; }
        q.Fault = 0;
        int ok = q.Any() ? 1 : 0;
        return unchecked(ok + 10 * caught + 1000 * q.Opens + 10000 * q.Moves + 10000000 * q.Closes);
    }""",
        "AnyNullRetry": """
    public static int AnyNullRetry(int x)
    {
        IEnumerable<int> bad = null;
        int caught = 0;
        try { bad.Any(); return -83; }
        catch (ArgumentNullException e) { caught = e.ParamName == "source" ? 1 : -11; }
        var good = new int[] { x, 3 };
        return caught * 10 + (good.Any() ? 1 : 0);
    }""",
    }
    for prefix, op, target in (("Some", "Any", "false"), ("All", "All", "true")):
        for shape, setup in (("Array", "var a = new int[] { x, 3, 8 };"),
                             ("List", "var a = new List<int>(); a.Add(x); a.Add(5); a.Add(8);")):
            name = prefix + shape + "Retry"
            methods[name] = f"""
    public static int {name}(int x)
    {{
        {setup}
        int calls = 0, caught = 0;
        Func<int, bool> test = n =>
        {{
            ++calls;
            GC.Collect();
            if (calls == 2) throw new FormatException();
            return calls == 1 ? {target} : (n & 1) != 0;
        }};
        try {{ a.{op}(test); return -84; }}
        catch (FormatException) {{ caught = 1; }}
        int ok = a.{op}(test) ? 1 : 0;
        return unchecked(ok + 10 * caught + 100 * calls);
    }}"""
        name = prefix + "CursorRetry"
        methods[name] = f"""
    public static int {name}(int x)
    {{
        var q = new Separate();
        q.Seed = x;
        q.Limit = 4;
        q.Stop = 3;
        q.Sense = {int(op == "All")};
        q.Fault = 6;
        int caught = 0;
        try {{ q.{op}(q.Match); return -85; }}
        catch (FormatException) when (q.Closes == 0) {{ caught = 1; }}
        q.Fault = 0;
        q.Moves = 0;
        q.Calls = 0;
        int ok = q.{op}(q.Match) ? 1 : 0;
        return unchecked(ok + 10 * caught + 1000 * q.Opens + 10000 * q.Moves +
                         100000 * q.Reads + 1000000 * q.Calls + 10000000 * q.Closes);
    }}"""
        name = prefix + "NullRetry"
        methods[name] = f"""
    public static int {name}(int x)
    {{
        var a = new int[] {{ x, 3 }};
        int caught = 0;
        try {{ a.{op}((Func<int, bool>)null); return -86; }}
        catch (ArgumentNullException e) {{ caught = e.ParamName == "predicate" ? 1 : -12; }}
        return caught * 10 + (a.{op}(n => (n & 1) != 0) ? 1 : 0);
    }}"""
    code, names = caller(methods)
    classes = "".join(receiver(k) for k in ("Separate", "Stream"))
    return "using System.Collections;\nusing System.Collections.Generic;\n" + code + classes, names


def check_recovery(out, fx, hosts):
    dll, names = compile_cases(out, recovery_source, "SequenceAnyAllRecovery")
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {k: v for k, v in reference.items() if k not in PROBES}
    result, paths = hosts_run(out / "loaded", hosts, dll, dependencies(fx), data)
    verify_host(result, data)
    dispatch, managed = map(read_rows, paths)
    require(not any(r[2] == "1002F" for r in dispatch), "legacy Any or All during recovery")
    roots = list(parse_events(managed))
    require(all(isinstance(f, LinkedFrame) and ((f.row[5] == LINQ and f.row[6] in (ANY, SOME, ALL)) or
                (f.row[5] == CORE and f.row[6] in ("0600A450", "06000989"))) for f in roots),
            "unexpected call outside Any or All recovery")
    frames = [f for f in roots if f.row[5] == LINQ]
    require(len(frames) == len(data) * len(INPUTS) * 2, "expected fault and retry frames")
    sha = digest(dll)
    pending = iter(frames)
    for name in data:
        token = SOME if name.startswith("Some") else ALL if name.startswith("All") else ANY
        for _ in INPUTS:
            first, second = next(pending), next(pending)
            for attempt, frame in ((True, first), (False, second)):
                require(frame.row[:2] == ("SumCases::" + name, sha) and frame.row[5:7] == (LINQ, token) and
                        frame.outcome == ("unwind" if attempt else "return"), name + " recovery outcome")
            if "Null" in name:
                site = "IL_0005" if token == ANY else "IL_000F"
                check_linq_error(child(first, 0, site, "06000555", LINQ, "06000555", True), True)
            elif "Stream" in name or "Cursor" in name:
                for frame in (first, second):
                    disposes = [c for c in frame.children if isinstance(c, LinkedEvent) and
                                c.event == "service" and c.row[5:7] == (CORE, "060015A4")]
                    require(len(disposes) == 1, name + " missing Dispose cleanup")
            elif "Array" in name or "List" in name:
                child(first, 0, "IL_0017", "2B000009", LINQ, "06000062")
                unwinds = [c for c in first.children if isinstance(c, LinkedEvent) and c.event == "callback-unwind"]
                require(len(unwinds) == 1, name + " span predicate unwind")
                child(second, 0, "IL_0017", "2B000009", LINQ, "06000062")
    require(next(pending, None) is None, "unexpected recovery frame")
    print("PASS fault and recovery", len(data) * len(INPUTS), "pairs", len(frames))


def check(out, fx, hosts):
    dll, names = prepare(out)
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {k: v for k, v in reference.items() if k not in PROBES}
    images = dependencies(fx)
    result, paths = hosts_run(out / "loaded", hosts, dll, images, data)
    verify_host(result, data)
    print("PASS sequence Any and All", len(data) * len(INPUTS), validate(data, *map(read_rows, paths), digest(dll)))
    controls = {k: data[k] for k in ("AnyStream", "AnyNegative", "SomeFirst", "AllMatchFault")}
    missing_core = [p for p in images if p.name != "System.Private.CoreLib.dll"]
    refused, paths = hosts_run(out / "no-core", hosts, dll, missing_core, controls)
    verify_host(refused, controls, controls, 5)
    require(not any(map(read_rows, paths)), "executed without CoreLib")
    print("PASS missing CoreLib refused", len(controls) * len(INPUTS))
    check_rejected(out / "unsupported", fx, hosts)
    check_generators(out / "generated", fx, hosts)
    check_recovery(out / "recovery", fx, hosts)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ("runtime", "hosts", "out"):
        parser.add_argument("--" + argument, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
