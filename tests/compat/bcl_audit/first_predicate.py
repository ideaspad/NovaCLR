"""Audit the closed Int32 First/FirstOrDefault predicate wrappers and Any."""
import argparse
import json
from pathlib import Path

from external_cases import build
from migration import require
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, SDK, dependencies, hosts_run, read_rows, verify_host
from linked_events import LinkedEvent, LinkedFrame, parse_events


ROOTS = {"Any": "0600001E", "First": "0600006A", "Default": "0600006D", "Explicit": "0600006E"}


def source():
    methods = {}
    for kind in ROOTS:
        member = kind if kind in ("First", "Any") else "FirstOrDefault"
        fallback = ", x" if kind == "Explicit" else ""
        call = f"a.{member}(match{fallback})"
        value = "(value ? 1 : 0)" if kind == "Any" else "value"
        for case, setup in (
            ("Array", "var a = new int[4]; a[0] = 9; a[1] = x; a[2] = 0; a[3] = 7;"),
            ("List", "var a = new System.Collections.Generic.List<int>(); a.Add(9); a.Add(x); a.Add(0); a.Add(7);"),
            ("Cursor", "var a = Enumerable.Range(9, 4);"),
        ):
            test = "n == 10" if case == "Cursor" else "n == x"
            methods[kind + case] = f"""{setup}
        int count = 0;
        Func<int, bool> match = n => {{
            if (++count > 2) throw new FormatException();
            return {test};
        }};
        var value = {call};
        return unchecked(count * 100 + {value});"""
            methods[kind + case + "Retry"] = f"""{setup}
        int count = 0;
        Func<int, bool> match = n => {{
            if (++count == 2) throw new FormatException();
            return {test};
        }};
        try {{ {call}; return -101; }}
        catch (FormatException) {{ }}
        var value = {call};
        return unchecked(count * 100 + {value});"""
        for case, setup in (
            ("Empty", "var a = new int[0];"),
            ("Missing", "var a = new System.Collections.Generic.List<int>(); a.Add(5); a.Add(8);"),
            ("NoCursorMatch", "var a = Enumerable.Range(5, 3);"),
        ):
            body = f"var value = {call}; return unchecked(count * 100 + {value});"
            if kind == "First":
                body = f"""try {{ {call}; return -102; }}
        catch (InvalidOperationException e) {{ return count * 100 + e.Message.Length; }}"""
            methods[kind + case] = f"""{setup}
        int count = 0;
        Func<int, bool> match = n => {{ ++count; return false; }};
        {body}"""
        for case, array, expected in (("Both", "null", "source"), ("Null", "new int[0]", "predicate")):
            methods[kind + case] = f"""int[] a = {array};
        Func<int, bool> match = null;
        try {{ {call}; return -103; }}
        catch (ArgumentNullException e) {{ return e.ParamName == "{expected}" ? 7 : -104; }}"""
        for case, action in (("Write", "a[1] = 3;"), ("Grow", "a.Add(4); a[1] = 3;")):
            methods[kind + case] = f"""var a = new System.Collections.Generic.List<int>();
        a.Add(9); a.Add(5); a.Add(7); a.Add(8);
        int count = 0;
        Func<int, bool> match = n => {{
            if (++count == 1) {{ {action} GC.Collect(); }}
            return n == 3 || n == 7;
        }};
        var value = {call};
        return count * 100 + {value};"""
    return caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})


def prepare(out):
    out.mkdir(parents=True)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}),
                                     encoding="utf-8")
    code, names = source()
    dll = build(out / "caller", "FirstPredicates", code,
                "<OutputType>Exe</OutputType><LangVersion>14</LangVersion></PropertyGroup>")
    return dll, names


def validate(data, dispatch, managed, dll):
    # Confirm wrapper, MethodSpec, checked helper, cursor cleanup and user
    # invocation order. Callback counts alone cannot prove original execution.
    require(not any(r[2] == "1002F" and r[3] in ("00000015", "00000018", "0000001D")
                    for r in dispatch), "legacy predicate operation")
    frames = [f for f in parse_events(managed)
              if isinstance(f, LinkedFrame) and f.row[5] == LINQ and f.row[6] in ROOTS.values()]
    members = {frame.row[4] for frame in frames}
    require(len(members) == len(ROOTS), "missing overload")
    entries = [(r[4], r[5], r[1], r[3]) for r in dispatch if r[2] == "28" and r[3] in members]
    require(entries == [(f.row[0], f.row[2], f.row[3], f.row[4]) for f in frames], "unexpected terminal site")
    exits = [r for r in dispatch if r[0] in ("System.Linq.Enumerable::First",
                                             "System.Linq.Enumerable::FirstOrDefault",
                                             "System.Linq.Enumerable::Any") and r[2] in ("20000", "20001")]
    require([(r[4], r[5], r[1], r[3], r[2]) for r in exits] ==
            [(f.row[0], f.row[2], f.row[3], f.row[6], "20000" if f.outcome == "return" else "20001")
             for f in frames], "unexpected wrapper return")
    pending = iter(frames)
    callbacks = exceptions = disposed = 0
    for name in data:
        kind = next(key for key in ROOTS if name.startswith(key))
        case = name[len(kind):]
        missing = case in ("Empty", "Missing", "NoCursorMatch")
        null = case in ("Null", "Both")
        for _ in INPUTS:
            for fault in ((True, False) if case.endswith("Retry") else (False,)):
                frame = next(pending)
                require(frame.row[:2] == ("SumCases::" + name, dll) and frame.row[4].startswith("2B") and
                        frame.row[5:7] == (LINQ, ROOTS[kind]), name + " wrapper")
                failure = missing and kind == "First"
                require(frame.outcome == ("unwind" if null or fault or failure else "return"), name + " outcome")
                exceptions += frame.outcome == "unwind"
                helper = frame
                if kind != "Any":
                    helper = frame.children[0]
                    require(isinstance(helper, LinkedFrame) and
                            helper.row[3:7] == ("IL_0004", "2B000046", LINQ, "06000071") and
                            helper.outcome == ("unwind" if null or fault else "return") and
                            len(frame.children) == 1 + failure, name + " TryGetFirst")
                first = helper.children[0]
                if null:
                    require(len(helper.children) == 1 and isinstance(first, LinkedFrame) and
                            first.outcome == "unwind" and first.row[5:7] == (LINQ, "06000555") and
                            first.row[3] == ("IL_0005" if case == "Both" else "IL_000F"), name + " null order")
                    continue
                require(isinstance(first, LinkedFrame) and first.outcome == "return" and
                        first.row[3:7] == ("IL_0017", "2B000009", LINQ, "06000062"), name + " span test")
                cursor = "Cursor" in case
                expected = {"Empty": 0, "Grow": 3, "NoCursorMatch": 3}.get(case, 2)
                site = ("IL_0063" if kind == "Any" else "IL_0066") if cursor else "IL_0034"
                calls = [c for c in helper.children if isinstance(c, LinkedEvent) and c.event == "callback"]
                outcomes = [c.event for c in helper.children if isinstance(c, LinkedEvent) and
                            c.event in ("callback-return", "callback-unwind")]
                wanted = ["callback-return"] * expected
                if fault:
                    wanted[-1] = "callback-unwind"
                require(len(calls) == expected and outcomes == wanted and
                        all(c.row[3:6] == (site, "0A00004C", dll) and ("<" + name + ">") in c.row[7]
                            for c in calls), name + " callback order")
                callbacks += len(calls)
                release = [c for c in helper.children if c.row[7] == "System.IDisposable::Dispose"]
                require(len(release) == int(cursor) and (not cursor or helper.children[-1] == release[0]),
                        name + " iterator disposal")
                disposed += len(release)
                if failure:
                    error = frame.children[-1]
                    require(isinstance(error, LinkedFrame) and error.outcome == "unwind" and
                            error.row[3:7] == ("IL_000C", "0600055A", LINQ, "0600055A"), name + " no match")
                    path = [(event.event, *event.row[5:7]) for event in error.events()]
                    for edge in (("enter", LINQ, "06000009"), ("enter", LINQ, "06000003"),
                                 ("enter", LINQ, "06000002"), ("enter", LINQ, "06000004"),
                                 ("service", CORE, "06002C7D"), ("service", CORE, "060018C5"),
                                 ("throw", LINQ, "0600055A")):
                        require(path.count(edge) == 1, name + " exception or neutral resource")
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
    samples = {name: data[name] for name in ("FirstArray", "DefaultArray", "ExplicitArray")}
    partial = [p for p in images if p.name != "System.Private.CoreLib.dll"]
    rejected, paths = hosts_run(out / "no-core", hosts, dll, partial, samples)
    verify_host(rejected, samples, samples, 5)
    require(not any(map(read_rows, paths)), "ran without CoreLib")
    print("PASS predicate wrappers", len(data) * len(INPUTS), stats)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("runtime", "hosts", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
