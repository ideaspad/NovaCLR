"""Audit Int32 Last(predicate) and both LastOrDefault predicate overloads."""
import argparse
from pathlib import Path

from migration import require
from single_cleanup import CURSOR
from single_predicate import exception_path, prepare as build_predicates
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, dependencies, hosts_run, read_rows, verify_host
from linked_events import LinkedEvent, LinkedFrame, parse_events


ROOTS = {"Last": "0600008A", "Default": "0600008D", "Explicit": "0600008E"}
ARRAY = "var a = new int[4]; a[0] = 3; a[1] = x; a[2] = 7; a[3] = 9;"


def source():
    methods = {}
    for kind in ROOTS:
        call = "a.Last(match)" if kind == "Last" else (
            "a.LastOrDefault(match, x)" if kind == "Explicit" else "a.LastOrDefault(match)")
        answer = f"var value = {call}; return unchecked(count * 100 + value);"
        missing = f"""try {{ {call}; return -100; }}
        catch (InvalidOperationException e) {{ return count * 100 + e.Message.Length; }}"""
        retry = f"""try {{ {call}; return -101; }}
        catch (FormatException) {{ }}
        {answer}"""
        for case, setup, test, body in (
            ("Array", ARRAY, """if (++count > 2) throw new FormatException();
            return n == 7;""", answer),
            ("ArrayWrite", ARRAY, """if (++count == 1) { a[1] = 17; a[0] = 8; GC.Collect(); }
            return n == 17 || n == 8;""", answer),
            ("ArrayRetry", ARRAY, """if (++count == 2) throw new FormatException();
            return count == 5;""", retry),
            ("Filter", ARRAY + " var q = a.Where(n => n != 7);",
             "++count; return count != 2;", answer.replace("a.", "q.")),
            ("Cursor", "var a = new Cursor(x);", "++count; return count == 1 || count == 3;", answer),
            ("Range", "var a = Enumerable.Range(x > 0 ? x - 3 : x, 4);", """if (++count > 2)
                throw new FormatException();
            return count == 2;""", answer),
            ("Repeat", "var a = Enumerable.Repeat(x, 4);", "return ++count == 1;", answer),
            ("RangeMissing", "var a = Enumerable.Range(-3, 4);", "++count; return false;",
             missing if kind == "Last" else answer),
            ("RepeatMissing", "var a = Enumerable.Repeat(x, 4);", "++count; return false;",
             missing if kind == "Last" else answer),
            ("ArrayMissing", ARRAY, "++count; return false;", missing if kind == "Last" else answer),
            ("CursorMissing", "var a = new Cursor(x);", "++count; return false;",
             missing if kind == "Last" else answer),
            ("Empty", "var a = new int[0];", "throw new FormatException();",
             missing if kind == "Last" else answer),
        ):
            methods[kind + case] = f"""{setup}
        int count = 0;
        Func<int, bool> match = n => {{ {test} }};
        {body}"""
        for case, array, expected in (("Both", "null", "source"), ("Null", "new int[0]", "predicate")):
            methods[kind + case] = f"""int[] a = {array};
        Func<int, bool> match = null;
        try {{ {call}; return -102; }}
        catch (ArgumentNullException e) {{ return e.ParamName == "{expected}" ? 7 : -103; }}"""
        for case, replace in (("Fault", False), ("Replace", True)):
            error = "ArgumentException" if replace else "FormatException"
            methods[kind + case] = f"""var a = new Cursor(x); a.Replace = {str(replace).lower()};
        int count = 0;
        Func<int, bool> match = n => {{
            if (++count == 3) throw new FormatException();
            return count == 1;
        }};
        try {{ {call}; return -104; }}
        catch ({error}) when (a.Closes == {int(replace)})
        {{ return count * 10000 + a.Opens * 1000 + a.Moves * 100 + a.Reads * 10 + a.Closes; }}
        catch (Exception) {{ return -105; }}"""
    text, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    return "using System.Collections;\nusing System.Collections.Generic;\n" + text + CURSOR, names


def prepare(out):
    return build_predicates(out, source, "LastPredicates")


def index_calls(helper, shape, count, name):
    image, size, element = {
        "Array": (CORE, "06000311", "06000312"),
        "Range": (LINQ, "06000260", "06000268"),
        "Repeat": (LINQ, "06000277", "06000280"),
    }[shape]
    frames = [c for c in helper.children if isinstance(c, LinkedFrame)]
    expected = [("IL_0032", "0A000048", image, size)] + [("IL_003E", "0A00009C", image, element)] * count
    require([f.row[3:7] for f in frames] == expected and all(f.outcome == "return" for f in frames),
            name + " indexed dispatch")
    for frame in frames:
        if shape == "Array":
            require(len(frame.children) == 1 and frame.children[0].event == "service" and
                    frame.children[0].row[3:7] == ("IL_0001", "2B00008F", CORE, "06008361"),
                    name + " array helper cast")
        elif shape == "Range":
            arithmetic = ([("IL_000C", CORE, "060016D9"), ("IL_0017", CORE, "060016B2")]
                          if frame.row[6] == size else
                          [("IL_0002", LINQ, size), ("IL_0016", CORE, "060016B2"), ("IL_0021", CORE, "0600167E")])
            require([(c.row[3], c.row[5], c.row[6]) for c in frame.children] == arithmetic and
                    all(isinstance(c, LinkedFrame) and c.outcome == "return" for c in frame.children),
                    name + " constrained integer dispatch")
        elif shape == "Repeat":
            require(not frame.children, name + " repeat fields")
    require([e.row[6] for e in helper.children if isinstance(e, LinkedEvent) and e.event == "service"] ==
            ["06001322"] * count, name + " unexpected cursor or native getter")


def cursor_calls(helper, case, count, fault, name, dll):
    # The cursor goes forward. After the first hit the second MoveNext,
    # Current and Invoke sites must be used until exhaustion or a throw.
    filtered = case == "Filter"
    operations = [("IL_005D", "GetEnumerator")]
    for i in range(count):
        first = not i or case == "CursorMissing"
        operations.extend((("IL_00A6" if first else "IL_0094", "MoveNext"),
                           ("IL_0068" if first else "IL_007D", "get_Current")))
    if not fault:
        operations.append(("IL_00A6" if case == "CursorMissing" else "IL_0094", "MoveNext"))
    operations.append(("IL_00B5", "Dispose"))
    if filtered:
        slots = {"GetEnumerator": "060001CD", "MoveNext": "06000375",
                 "get_Current": "060001CA", "Dispose": "060001CC"}
        actual = [(f.row[3], f.row[5], f.row[6], f.outcome) for f in helper.children if isinstance(f, LinkedFrame)]
        expected = [(site, LINQ, slots[op], "return") for site, op in operations]
    else:
        actual = [(c.row[3], c.row[5], c.row[7], c.event) for c in helper.children
                  if isinstance(c, LinkedEvent) and c.row[7].startswith("Cursor::") and
                  c.event in ("callback-return", "callback-unwind")]
        expected = [(site, dll, "Cursor::" + op,
                     "callback-unwind" if op == "Dispose" and case == "Replace" else "callback-return")
                    for site, op in operations]
    require(actual == expected and helper.children[-1].row[3] == "IL_00B5", name + " cursor lifetime")


def audit_lookup(helper, case, fault, name, dll):
    count = {"Array": 2, "ArrayWrite": 3, "ArrayRetry": 2 if fault else 3, "Filter": 3,
             "Fault": 3, "Replace": 3, "Range": 2, "Repeat": 1, "Empty": 0}.get(case, 4)
    indexed = case.startswith(("Array", "Range", "Repeat")) or case == "Empty"
    failed = fault or case in ("Fault", "Replace")
    if indexed:
        shape = case.removesuffix("Missing")
        index_calls(helper, shape if shape in ("Range", "Repeat") else "Array", count, name)
        sites = ["IL_0046"] * count
    else:
        cursor_calls(helper, case, count, failed, name, dll)
        sites = ["IL_0072" if i == 0 or case == "CursorMissing" else "IL_0087" for i in range(count)]
    events = [c for c in helper.children if isinstance(c, LinkedEvent) and c.row[4] == "0A00004C"]
    require(len(events) == 3 * count, name + " callback count")
    for i, site in enumerate(sites):
        call, enter, exit_event = events[3 * i:3 * i + 3]
        require(call.row[3:7] == (site, "0A00004C", CORE, "06001322") and call.event == "service" and
                enter.event == "callback" and enter.row == exit_event.row and enter.row[5] == dll and
                enter.row[1:4] == (LINQ, "06000091", site) and ("<" + name + ">") in enter.row[7] and
                exit_event.event == ("callback-unwind" if failed and i + 1 == count else "callback-return"),
                name + " callback site or unwind")
    return count, int(not indexed)


def validate(data, dispatch, managed, dll):
    # Confirm wrapper, MethodSpec, checked helper, cursor cleanup and user
    # invocation order. Callback counts alone cannot prove original execution.
    require(not any(r[2] == "1002F" and r[3] in ("00000016", "00000019")
                    for r in dispatch), "legacy predicate operation")
    frames = [f for f in parse_events(managed)
              if isinstance(f, LinkedFrame) and f.row[5] == LINQ and f.row[6] in ROOTS.values()]
    members = {frame.row[4] for frame in frames}
    require(len(members) == len(ROOTS), "missing overload")
    entries = [(r[4], r[5], r[1], r[3]) for r in dispatch if r[2] == "28" and r[3] in members]
    require(entries == [(f.row[0], f.row[2], f.row[3], f.row[4]) for f in frames], "unexpected terminal site")
    exits = [r for r in dispatch if r[0] in ("System.Linq.Enumerable::Last",
                                             "System.Linq.Enumerable::LastOrDefault") and r[2] in ("20000", "20001")]
    require([(r[4], r[5], r[1], r[3], r[2]) for r in exits] ==
            [(f.row[0], f.row[2], f.row[3], f.row[6], "20000" if f.outcome == "return" else "20001")
             for f in frames], "unexpected wrapper return")
    pending = iter(frames)
    callbacks = exceptions = disposed = 0
    for name in data:
        kind = next(key for key in ROOTS if name.startswith(key))
        case = name[len(kind):]
        missing = case.startswith("Empty") or case.endswith("Missing")
        null = case in ("Null", "Both")
        for _ in INPUTS:
            for fault in ((True, False) if case.endswith("Retry") else (False,)):
                frame = next(pending)
                require(frame.row[:2] == ("SumCases::" + name, dll) and frame.row[4].startswith("2B") and
                        frame.row[5:7] == (LINQ, ROOTS[kind]), name + " wrapper")
                no_match = missing and kind == "Last"
                failed = null or fault or case in ("Fault", "Replace")
                require(frame.outcome == ("unwind" if failed or no_match else "return"), name + " outcome")
                exceptions += frame.outcome == "unwind"
                helper = frame.children[0]
                require(isinstance(helper, LinkedFrame) and
                        helper.row[3:7] == ("IL_0004", "2B00005C", LINQ, "06000091") and
                        helper.outcome == ("unwind" if failed else "return") and
                        len(frame.children) == 1 + no_match, name + " TryGetLast")
                if null:
                    first = helper.children[0]
                    require(len(helper.children) == 1 and isinstance(first, LinkedFrame) and
                            first.outcome == "unwind" and first.row[5:7] == (LINQ, "06000555") and
                            first.row[3] == ("IL_0005" if case == "Both" else "IL_000F"), name + " null order")
                    continue
                calls, releases = audit_lookup(helper, case, fault, name, dll)
                callbacks += calls
                disposed += releases
                if no_match:
                    exception_path(frame.children[-1], "IL_000C", False, name)
    require(next(pending, None) is None, "extra wrapper")
    for owner, token, event in ((LINQ, "0600000A", "enter"), (CORE, "06002C6B", "service")):
        require(sum(row[5:7] == (owner, token) and row[-1] == event for row in managed) == 1,
                "unexpected resource initialization")
    return {"entries": len(frames), "callbacks": callbacks, "unwinds": exceptions, "disposals": disposed}


def check(out, fx, hosts):
    dll, names = prepare(out)
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {name: values for name, values in reference.items() if name not in PROBES}
    images = dependencies(fx)
    result, traces = hosts_run(out / "loaded", hosts, dll, images, data)
    verify_host(result, data)
    stats = validate(data, *map(read_rows, traces), digest(dll))
    samples = {name: data[name] for name in ("LastArray", "DefaultArray", "ExplicitArray")}
    partial = [p for p in images if p.name != "System.Private.CoreLib.dll"]
    rejected, paths = hosts_run(out / "no-core", hosts, dll, partial, samples)
    verify_host(rejected, samples, samples, 5)
    require(not any(map(read_rows, paths)), "ran without CoreLib")
    absent = [p for p in images if p.name != "System.Linq.dll"]
    legacy, paths = hosts_run(out / "no-linq", hosts, dll, absent, samples)
    verify_host(legacy, samples)
    require(not read_rows(paths[1]) and
            sum(r[2] == "1002F" and r[3] in ("00000016", "00000019") for r in read_rows(paths[0])) ==
            len(samples) * len(INPUTS), "unregistered sequence path")
    print("PASS Last predicates", len(data) * len(INPUTS), stats)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("runtime", "hosts", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
