"""Compare Single and SingleOrDefault predicate overloads with the pinned .NET implementation."""
import argparse
import json
from pathlib import Path

from external_cases import build
from migration import require
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, SDK, dependencies, hosts_run, read_rows, verify_host
from linked_events import LinkedEvent, LinkedFrame, parse_events


ROOTS = {"Single": "060000FF", "Default": "06000102", "Explicit": "06000103"}
SOURCES = {
    "Array": "var a = new int[4]; a[0] = 3; a[1] = x; a[2] = 7; a[3] = 9;",
    "List": "var a = new System.Collections.Generic.List<int>(); a.Add(3); a.Add(x); a.Add(7); a.Add(9);",
    "Cursor": "var a = Enumerable.Range(3, 4);",
}


def source():
    methods = {}
    for kind in ROOTS:
        suffix = ", x" if kind == "Explicit" else ""
        member = "Single" if kind == "Single" else "SingleOrDefault"
        call = f"a.{member}(match{suffix})"
        success = f"var value = {call}; return unchecked(count * 100 + value);"
        error = f"""try {{ {call}; return -101; }}
        catch (InvalidOperationException e) {{ return count * 100 + e.Message.Length; }}"""
        retry = f"""try {{ {call}; return -102; }}
        catch (FormatException) {{ }}
        {success}"""
        for shape, setup in SOURCES.items():
            for case, match, body in (
                ("One", "return ++count == 2;", success),
                ("Many", """if (++count > 3) throw new FormatException();
            return count == 1 || count == 3;""", error),
                ("Retry", """if (++count == 3) throw new FormatException();
            return count == 1 || count == 5;""", retry),
                ("Missing", "++count; return false;", error if kind == "Single" else success),
            ):
                methods[kind + shape + case] = f"""{setup}
        int count = 0;
        Func<int, bool> match = n => {{ {match} }};
        {body}"""
        for case, setup in (("Empty", "var a = new int[0];"),
                            ("EmptyList", "var a = new System.Collections.Generic.List<int>();")):
            methods[kind + case] = f"""{setup}
        int count = 0;
        Func<int, bool> match = n => {{ throw new FormatException(); }};
        {error if kind == "Single" else success}"""
        for case, array, expected in (("Both", "null", "source"), ("Null", "new int[0]", "predicate")):
            methods[kind + case] = f"""int[] a = {array};
        Func<int, bool> match = null;
        try {{ {call}; return -103; }}
        catch (ArgumentNullException e) {{ return e.ParamName == "{expected}" ? 7 : -104; }}"""
        # A List span keeps its original length and backing store after Add.
        for case, change in (("Write", ""), ("Grow", "a.Add(8);")):
            methods[kind + case] = f"""{SOURCES['List']}
        int count = 0;
        Func<int, bool> match = n => {{
            if (++count == 1) {{ {change} a[1] = 11; GC.Collect(); }}
            return count == 2;
        }};
        {success}"""
    return caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})


def prepare(out, generate=source, assembly="SinglePredicates"):
    out.mkdir(parents=True)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}),
                                     encoding="utf-8")
    code, names = generate()
    dll = build(out / "caller", assembly, code,
                "<OutputType>Exe</OutputType><LangVersion>14</LangVersion></PropertyGroup>")
    return dll, names


def exception_path(error, site, multiple, name):
    token, getter = ("06000558", "06000007") if multiple else ("0600055A", "06000009")
    require(isinstance(error, LinkedFrame) and error.outcome == "unwind" and
            error.row[3:7] == (site, token, LINQ, token), name + " throw helper")
    path = [(e.event, *e.row[5:7]) for e in error.events()]
    for edge in (("enter", LINQ, getter), ("enter", LINQ, "06000003"), ("enter", LINQ, "06000002"),
                 ("enter", LINQ, "06000004"), ("service", CORE, "06002C7D"),
                 ("service", CORE, "060018C5"), ("throw", LINQ, token)):
        require(path.count(edge) == 1, name + " exception or neutral resource")


def audit_predicate(helper, name, case, fault, dll):
    # The IL has separate call sites before the first hit and after it.
    # Scanning past a second match or leaking the enumerator is observable.
    cursor = case.startswith("Cursor")
    many = case.endswith("Many")
    count = 0 if case.startswith("Empty") else 3 if many or fault else 4
    prefix = count if case.endswith("Missing") else 1 if many or fault else min(count, 2)
    sites = ("IL_0090", "IL_00A0") if cursor else ("IL_0032", "IL_004D")
    wanted = [sites[0]] * prefix + [sites[1]] * (count - prefix)
    first = helper.children[0]
    require(isinstance(first, LinkedFrame) and first.outcome == "return" and
            first.row[3:7] == ("IL_0017", "2B000009", LINQ, "06000062"), name + " span test")
    events = [c for c in helper.children if isinstance(c, LinkedEvent)]
    calls = [c for c in events if c.event == "callback"]
    returns = [c for c in events if c.event in ("callback-unwind", "callback-return")]
    require([c.row[3] for c in calls] == wanted and len(returns) == count, name + " call sites")
    for i, (call, done) in enumerate(zip(calls, returns, strict=True)):
        require(call.row == done.row and call.row[1:3] == (LINQ, "06000105") and
                call.row[4:6] == ("0A00004C", dll) and ("<" + name + ">") in call.row[7] and
                done.event == ("callback-unwind" if fault and i + 1 == count else "callback-return"),
                name + " predicate entry or exit")
    # Check the actual source reads as well as the delegate. Only completed
    # scans may perform the final length test or a false MoveNext.
    probe = ("IL_00BE", "IL_00AD", "0600A147") if cursor else ("IL_0073", "IL_0060", "06001CDA")
    read = ("IL_0086", "IL_009B", "0600A412") if cursor else ("IL_0025", "IL_0043", "06001CD9")
    sequence = [("IL_007D", "0600A411")] if cursor else []
    for i, site in enumerate(wanted):
        phase = int(i >= prefix)
        sequence.extend(((probe[phase], probe[2]), (read[phase], read[2]), (site, "06001322")))
    if not fault and not many:
        sequence.append((probe[int(prefix < count)], probe[2]))
    if cursor:
        sequence.append(("IL_00CB", "060015A4"))
    actual = [(c.row[3], c.row[6]) for c in events if c.event == "service" and c.row[5] == CORE]
    require(sequence == actual, name + " cursor or span reads")
    release = [c for c in events if c.row[7] == "System.IDisposable::Dispose"]
    require(len(release) == int(cursor) and (not cursor or helper.children[-1] == release[0]),
            name + " disposal after exit")
    if many:
        exception_path(helper.children[-2 if cursor else -1], "IL_00A7" if cursor else "IL_0054", True, name)
    return len(calls), len(release)


def validate(data, dispatch, managed, dll):
    # Confirm wrapper, MethodSpec, checked helper, cursor cleanup and user
    # invocation order. Callback counts alone cannot prove original execution.
    require(not any(r[2] == "1002F" and r[3] in ("00000017", "0000001A")
                    for r in dispatch), "legacy predicate operation")
    frames = [f for f in parse_events(managed)
              if isinstance(f, LinkedFrame) and f.row[5] == LINQ and f.row[6] in ROOTS.values()]
    members = {frame.row[4] for frame in frames}
    require(len(members) == len(ROOTS), "missing overload")
    entries = [(r[4], r[5], r[1], r[3]) for r in dispatch if r[2] == "28" and r[3] in members]
    require(entries == [(f.row[0], f.row[2], f.row[3], f.row[4]) for f in frames], "unexpected terminal site")
    exits = [r for r in dispatch if r[0] in ("System.Linq.Enumerable::Single",
                                             "System.Linq.Enumerable::SingleOrDefault") and r[2] in ("20000", "20001")]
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
                no_match = missing and kind == "Single"
                failed = null or fault or case.endswith("Many")
                require(frame.outcome == ("unwind" if failed or no_match else "return"), name + " outcome")
                exceptions += frame.outcome == "unwind"
                helper = frame.children[0]
                require(isinstance(helper, LinkedFrame) and
                        helper.row[3:7] == ("IL_0004", "2B0000C7", LINQ, "06000105") and
                        helper.outcome == ("unwind" if failed else "return") and
                        len(frame.children) == 1 + no_match, name + " TryGetSingle")
                if null:
                    first = helper.children[0]
                    require(len(helper.children) == 1 and isinstance(first, LinkedFrame) and
                            first.outcome == "unwind" and first.row[5:7] == (LINQ, "06000555") and
                            first.row[3] == ("IL_0005" if case == "Both" else "IL_000F"), name + " null order")
                    continue
                calls, releases = audit_predicate(helper, name, case, fault, dll)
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
    samples = {name: data[name] for name in ("SingleArrayOne", "DefaultArrayOne", "ExplicitArrayOne")}
    partial = [p for p in images if p.name != "System.Private.CoreLib.dll"]
    rejected, paths = hosts_run(out / "no-core", hosts, dll, partial, samples)
    verify_host(rejected, samples, samples, 5)
    require(not any(map(read_rows, paths)), "ran without CoreLib")
    absent = [p for p in images if p.name != "System.Linq.dll"]
    legacy, paths = hosts_run(out / "no-linq", hosts, dll, absent, samples)
    verify_host(legacy, samples)
    require(not read_rows(paths[1]) and
            sum(r[2] == "1002F" and r[3] in ("00000017", "0000001A") for r in read_rows(paths[0])) ==
            len(samples) * len(INPUTS), "unregistered sequence path")
    print("PASS Single predicates", len(data) * len(INPUTS), stats)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("runtime", "hosts", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
