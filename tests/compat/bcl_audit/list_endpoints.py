"""Exercise indexed Last and span-based Single on concrete and interface lists."""
import argparse
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))

from linked_events import LinkedEvent, LinkedFrame, parse_events
from list_item_linked import INVALID
from migration import require
from single_predicate import exception_path, prepare as compile_cases
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, dependencies, hosts_run, read_rows, verify_host


ROOTS = {"Last": "0600008A", "LastDefault": "0600008D", "LastValue": "0600008E",
         "Single": "060000FF", "SingleDefault": "06000102", "SingleValue": "06000103"}
LIST = "var a = new List<int>(4);"
FILLED = LIST + " a.Add(3); a.Add(x); a.Add(7); a.Add(9);"


def source():
    methods = {}
    for kind in ROOTS:
        terminal = "Last" if kind.startswith("Last") else "Single"
        member = terminal if kind == terminal else terminal + "OrDefault"
        call = f"q.{member}(match{', x' if kind.endswith('Value') else ''})"
        success = f"var value = {call}; return unchecked(count * 100 + value);"
        error = f"""try {{ {call}; return -101; }}
        catch (InvalidOperationException e) {{ return count * 100 + e.Message.Length; }}"""
        missing = error if kind == terminal else success
        bounds = f"""try {{ {call}; return -102; }}
        catch (ArgumentOutOfRangeException e) when (count == 1)
        {{ return e.ParamName == "index" ? e.Message.Length + count : -103; }}"""
        retry = f"""try {{ {call}; return -104; }}
        catch (FormatException) {{ }}
        {success}"""
        hit = ("""if (++count > 2) throw new FormatException();
            return count == 2;""" if terminal == "Last" else "return ++count == 2;")
        # Growth replaces the array. A List indexer must see the replacement,
        # while TryGetSpan retains the old backing array and its original size.
        for case, setup, match, body in (
            ("Hit", FILLED, hit, success),
            ("Grow", FILLED, """if (++count == 1) { a.Add(33); a[1] = 17; a[2] = 23; GC.Collect(); }
            return count == 3;""", success),
            ("Write", FILLED, """if (++count == 1) { a[1] = 17; a[2] = 23; GC.Collect(); }
            return count == 3;""", success),
            ("Remove", FILLED, """if (++count == 1) { a.RemoveAt(0); GC.Collect(); }
            return count == 2;""", success),
            ("Clear", FILLED, """if (++count == 1) { a.Clear(); GC.Collect(); }
            return count == 3;""", bounds if terminal == "Last" else success),
            ("Retry", FILLED, """if (++count == 2) throw new FormatException();
            return count == 4;""", retry),
            ("Missing", FILLED, "++count; return false;", missing),
            ("Empty", LIST, "throw new FormatException();", missing),
            ("Many", FILLED, """if (++count > 3) throw new FormatException();
            return count == 1 || count == 3;""", error if terminal == "Single" else success),
        ):
            views = [("Direct", "List<int>"), ("Interface", "IList<int>")]
            if case == "Hit":
                views.append(("ReadOnly", "IReadOnlyList<int>"))
            for view, contract in views:
                methods[kind + view + case] = f"""{setup}
        {contract} q = a;
        int count = 0;
        Func<int, bool> match = n => {{ {match} }};
        {body}"""
        for case, setup, parameter in (("Null", "new List<int>()", "predicate"), ("Both", "null", "source")):
            methods[kind + case] = f"""IList<int> q = {setup};
        Func<int, bool> match = null;
        try {{ {call}; return -105; }}
        catch (ArgumentNullException e) {{ return e.ParamName == "{parameter}" ? 6 : -106; }}"""
    text, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    # The oracle must prove that Release retained both static interface
    # locals. A call compiled directly from List<T> would not exercise them.
    inspect = """        foreach (var method in typeof(SumCases).GetMethods())
        {
            var name = method.Name;
            if (!name.EndsWith("InterfaceHit") && !name.EndsWith("ReadOnlyHit")) continue;
            var expected = name.EndsWith("ReadOnlyHit") ? typeof(IReadOnlyList<int>) : typeof(IList<int>);
            if (!method.GetMethodBody().LocalVariables.Any(local => local.LocalType == expected))
                throw new InvalidOperationException(name);
        }
"""
    text = text.replace("        Console.Error.WriteLine", inspect + "        Console.Error.WriteLine")
    return "using System.Collections.Generic;\n" + text, names


def prepare(out):
    return compile_cases(out, source, "ListEndpoints")


def check_callbacks(helper, name, dll, fault, sites):
    calls = [e for e in helper.children if isinstance(e, LinkedEvent) and e.row[4] == "0A00004C"]
    require(len(calls) == 3 * len(sites), name + " delegate count")
    for i, site in enumerate(sites):
        service, enter, close = calls[3 * i:3 * i + 3]
        require(service.event == "service" and service.row[3:7] == (site, "0A00004C", CORE, "06001322") and
                enter.event == "callback" and enter.row == close.row and enter.row[1:5] == service.row[1:5] and
                enter.row[5] == dll and ("<" + name + ">") in enter.row[7] and
                close.event == ("callback-unwind" if fault and i + 1 == len(sites) else "callback-return"),
                name + " predicate site or outcome")


def check_mutations(managed, dll):
    # The event reader treats calls made by a callback as new roots.
    # Check their exact ordering within each suspended Invoke.
    edits = {"Grow": ["0600A450", "0600A44C", "0600A44C"], "Write": ["0600A44C", "0600A44C"],
             "Remove": ["0600A481"], "Clear": ["0600A458"]}
    first = False
    for i, row in enumerate(managed):
        if row[5] == LINQ and row[6] in ROOTS.values() and row[-1] == "enter":
            first = True
        if row[-1] != "callback" or row[5] != dll:
            continue
        expected = next((v for k, v in edits.items() if row[0].endswith(k)), []) if first else []
        first = False
        writes = []
        resized = False
        for j in range(i + 1, len(managed)):
            event = managed[j]
            if event[-1] in ("callback-return", "callback-unwind"):
                require(row[:-1] == event[:-1], row[0] + " callback exit")
                break
            if event[1:3] == (dll, row[6]) and event[5] == CORE and event[-1] == "enter":
                writes.append(event[6])
            if event[5:7] == (CORE, "0600A444") and event[-1] == "enter":
                resized = True
        require(writes == expected and resized == ("0600A450" in expected), row[0] + " mutation")


def check_indexed(helper, name, case, dll, fault):
    calls = {"Hit": 2, "Grow": 3, "Write": 3, "Remove": 2, "Clear": 1,
             "Retry": 2, "Missing": 4, "Empty": 0, "Many": 1}[case]
    clear = case == "Clear"
    check_callbacks(helper, name, dll, fault, ["IL_0046"] * calls)
    children = [c for c in helper.children if c.row[1] == LINQ]
    require(len(children) == 1 + calls * 4 + clear, name + " indexed path")
    size = children[0]
    require(isinstance(size, LinkedFrame) and not size.children and size.outcome == "return" and
            size.row[3:7] == ("IL_0032", "0A000048", CORE, "0600A445"), name + " count slot")
    for i in range(calls + clear):
        item = children[1 + i * 4]
        invalid = clear and i == calls
        require(isinstance(item, LinkedFrame) and
                item.row[3:7] == ("IL_003E", "0A00009C", CORE, "0600A44B") and
                item.outcome == ("unwind" if invalid else "return"), name + " item slot")
        trace = [(e.row[6], e.row[7], e.event) for e in item.events()]
        require(trace[1:-1] == (INVALID if invalid else []), name + " bounds helper and resource")
    return calls, calls + clear


def check_span(helper, name, case, dll, fault):
    many = case == "Many"
    count = 0 if case == "Empty" else 3 if many else 2 if fault else 4
    prefix = 1 if many else 3 if case in ("Grow", "Write", "Clear") else count if case == "Missing" else 2
    sites = ["IL_0032" if i < prefix else "IL_004D" for i in range(count)]
    check_callbacks(helper, name, dll, fault, sites)
    span = helper.children[0]
    require(isinstance(span, LinkedFrame) and span.outcome == "return" and
            span.row[3:7] == ("IL_0017", "2B000009", LINQ, "06000062") and
            [(e.row[3], e.row[6]) for e in span.children if e.row[6] == "06007CAC"] ==
            [("IL_004A", "06007CAC")], name + " list backing span")
    expected = []
    for i, site in enumerate(sites):
        expected.extend((("IL_0073" if i < prefix else "IL_0060", "06001CDA"),
                         ("IL_0025" if i < prefix else "IL_0043", "06001CD9"), (site, "06001322")))
    if not fault and not many:
        expected.append(("IL_0073" if count < prefix or case == "Missing" else "IL_0060", "06001CDA"))
    services = [(c.row[3], c.row[6]) for c in helper.children
                if isinstance(c, LinkedEvent) and c.event == "service" and c.row[5] == CORE]
    require(services == expected, name + " span probes")
    if many:
        exception_path(helper.children[-1], "IL_0054", True, name)
    return count


def terminal_frames(dispatch, managed, roots):
    legacy = {"00000002", "00000003", "00000008", "00000009", "00000016", "00000017", "00000019", "0000001A"}
    require(not any(r[2] == "1002F" and r[3] in legacy for r in dispatch), "legacy terminal")
    frames = [f for f in parse_events(managed) if isinstance(f, LinkedFrame) and
              f.row[5] == LINQ and f.row[6] in roots.values()]
    members = {f.row[4] for f in frames}
    require(len(members) == len(roots), "missing overload")
    entries = [(r[4], r[5], r[1], r[3]) for r in dispatch if r[2] == "28" and r[3] in members]
    require(entries == [(f.row[0], f.row[2], f.row[3], f.row[4]) for f in frames], "unexpected terminal site")
    exits = [(r[4], r[5], r[1], r[3], r[2]) for r in dispatch
             if r[0].startswith(("System.Linq.Enumerable::Last", "System.Linq.Enumerable::Single"))
             and r[2] in ("20000", "20001")]
    require(exits == [(f.row[0], f.row[2], f.row[3], f.row[6], "20000" if f.outcome == "return" else "20001")
                      for f in frames], "unexpected terminal return")
    return frames


def validate(data, dispatch, managed, dll):
    frames = terminal_frames(dispatch, managed, ROOTS)
    check_mutations(managed, dll)
    pending = iter(frames)
    counts = items = spans = callbacks = unwinds = bounds = 0
    for name in data:
        kind = max((k for k in ROOTS if name.startswith(k)), key=len)
        last = kind.startswith("Last")
        case = name[len(kind):].removeprefix("Direct").removeprefix("Interface").removeprefix("ReadOnly")
        null = case in ("Both", "Null")
        missing = case in ("Empty", "Missing") and kind in ("Last", "Single")
        for _ in INPUTS:
            for fault in ((True, False) if case == "Retry" else (False,)):
                frame = next(pending)
                failed = null or fault or case == ("Clear" if last else "Many")
                require(frame.row[:2] == ("SumCases::" + name, dll) and frame.row[4].startswith("2B") and
                        frame.row[6] == ROOTS[kind] and len(frame.children) == 1 + missing and
                        frame.outcome == ("unwind" if failed or missing else "return"), name + " wrapper")
                unwinds += frame.outcome == "unwind"
                helper = frame.children[0]
                target = ("2B00005C", LINQ, "06000091") if last else ("2B0000C7", LINQ, "06000105")
                require(isinstance(helper, LinkedFrame) and helper.row[3:7] == ("IL_0004", *target) and
                        helper.outcome == ("unwind" if failed else "return"), name + " lookup helper")
                if null:
                    site = "IL_0005" if case == "Both" else "IL_000F"
                    first = helper.children[0]
                    require(len(helper.children) == 1 and isinstance(first, LinkedFrame) and
                            first.outcome == "unwind" and first.row[3:7] == (site, "06000555", LINQ, "06000555"),
                            name + " null order")
                elif last:
                    calls, reads = check_indexed(helper, name, case, dll, fault)
                    counts += 1
                    items += reads
                    callbacks += calls
                    bounds += case == "Clear"
                else:
                    callbacks += check_span(helper, name, case, dll, fault)
                    spans += 1
                if missing:
                    exception_path(frame.children[-1], "IL_000C", False, name)
    require(next(pending, None) is None, "extra terminal entry")
    filters = [(r[6], r[-1]) for r in managed if r[-1] in ("suspend", "resume")]
    require(filters == [("06002452", "suspend"), ("06002452", "resume")] * bounds,
            "first-pass filter before ThrowHelper unwind")
    return dict(entries=len(frames), counts=counts, items=items, spans=spans,
                callbacks=callbacks, unwinds=unwinds, bounds=bounds)


def check(out, fx, hosts):
    dll, names = prepare(out)
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {k: v for k, v in reference.items() if k not in PROBES}
    result, paths = hosts_run(out / "loaded", hosts, dll, dependencies(fx), data)
    verify_host(result, data)
    stats = validate(data, *map(read_rows, paths), digest(dll))
    print("PASS List endpoints", len(data) * len(INPUTS), stats)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ("runtime", "hosts", "out"):
        parser.add_argument("--" + argument, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
