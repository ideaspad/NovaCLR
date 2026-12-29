"""Exercise deferred non-indexed Where / Select via original Enumerable IL."""
import argparse
from collections import Counter
import json
from pathlib import Path

from external_cases import build
from filter_events import ANY, acquire, dispose, listener, move, producer
from linked_events import LinkedEvent, LinkedFrame, parse_events
from migration import require
from sum_cases import INPUTS, PROBES, caller, digest, run
from sum_int64 import CORE, LINQ, SDK, dependencies, hosts_run, read_rows, verify_host
from sum_nullable import PUBLIC, SITES, check_call, check_service


def source():
    methods = {}
    start = """var a = new int[4];
        a[0] = 1; a[1] = 2; a[2] = 3; a[3] = 4;
        int tests = 0, calls = 0;
        """
    accept = """Func<int, bool> accept = item =>
        {
            ++tests;
            GC.Collect();
            return (item & 1) != 0;
        };
        """
    for stem, scalar in (("Int", "int"), ("Long", "long"), ("MaybeInt", "int?"), ("MaybeLong", "long?")):
        wide = "long" in scalar
        value = "((long)item << 36) + (x & 63)" if wide else "item + (x & 63)"
        result = "query.Sum()" + (".GetValueOrDefault()" if scalar.endswith("?") else "")

        def fold(name):
            return f"((int)({name} >> 32) ^ (int){name})" if wide else name

        mapping = f"""Func<int, {scalar}> map = item =>
        {{
            ++calls;
            if ((item & 1) == 0) throw new InvalidOperationException();
            GC.Collect();
            {"if (item == 3) return null;" if scalar.endswith("?") else ""}
            return {value};
        }};
        """
        methods[stem + "Repeat"] = start + accept + mapping + f"""var query = a.Where(accept).Select(map);
        if (tests != 0 || calls != 0) return -101;
        a[1] = 5;
        var first = {result};
        a[0] = 2;
        var second = {result};
        return (tests << 23) ^ (calls << 18) ^ ({fold("first")} << 9) ^ {fold("second")};"""
        methods[stem + "None"] = start + accept.replace("(item & 1) != 0", "false") + mapping + f"""
        var query = a.Where(accept).Select(map);
        var sum = {result};
        return (tests << 12) ^ (calls << 8) ^ {fold("sum")};"""
        methods[stem + "Empty"] = start + accept + mapping + f"""var query = new int[0].Where(accept).Select(map);
        var sum = {result};
        return (tests << 12) ^ (calls << 8) ^ {fold("sum")};"""
        if scalar.endswith("?"):
            continue
        for failure in ("Predicate", "Selector"):
            p = accept.replace("++tests;", "if (++tests == 2) throw new ArgumentException();")
            m = mapping.replace("++calls;", "if (++calls == 2) throw new ArgumentException();")
            callbacks = (p + mapping if failure == "Predicate" else accept + m)
            methods[stem + failure + "Retry"] = start + callbacks + f"""var query = a.Where(accept).Select(map);
        try {{ query.Sum(); return -102; }}
        catch (ArgumentException) {{ a[2] = 7; }}
        var sum = query.Sum();
        return (tests << 16) ^ (calls << 8) ^ {fold("sum")};"""
        methods[stem + "Overflow"] = start + accept.replace("GC.Collect();",
            "if (item == 4) throw new InvalidOperationException();") + f"""Func<int, {scalar}> map = item =>
        {{
            ++calls;
            return item == 1 ? {scalar}.MaxValue : 1;
        }};
        try {{ a.Where(accept).Select(map).Sum(); return -103; }}
        catch (OverflowException) {{ return tests * 10 + calls; }}"""
    methods["WhereOnly"] = start + accept + """var query = a.Where(accept);
        var first = query.Sum();
        a[1] = 7;
        var second = query.Sum();
        return (tests << 16) ^ (calls << 12) ^ (first << 8) ^ second;"""
    methods["Nested"] = start + accept + """Func<int, int> map = item =>
        {
            ++calls;
            var b = new int[2];
            b[0] = item;
            b[1] = 8;
            return b.Where(accept).Select(n => n + 2).Sum();
        };
        var sum = a.Where(accept).Select(map).Sum();
        return (tests << 16) ^ (calls << 8) ^ sum;"""
    for suffix, seq, predicate, argument in (
            ("Source", "((int[])null)", "item => true", "source"),
            ("Predicate", "new int[0]", "(Func<int, bool>)null", "predicate"),
            ("Both", "((int[])null)", "(Func<int, bool>)null", "source"),
            ("Selector", "new int[4]", "item => true", "selector")):
        transform = ".Select((Func<int, int>)null)" if argument == "selector" else ""
        methods["Null" + suffix] = f"""try {{ {seq}.Where({predicate}){transform}; return -104; }}
        catch (ArgumentNullException e) {{ return e.ParamName == "{argument}" ? 7 : -105; }}"""
    for mode in ("Early", "Miss", "Empty", "Retry"):
        act = {"Early": "if (item != 10) throw new InvalidOperationException(); return true;",
               "Miss": "return item == 20;", "Empty": "throw new InvalidOperationException();",
               "Retry": "if (checkedCount == 1) throw new ArgumentException(); return item == 30;"}[mode]
        sequence = "new int[0]" if mode == "Empty" else "a"
        retry = """try { query.Any(match); return -106; }
        catch (ArgumentException) { }
        """ if mode == "Retry" else ""
        methods["Any" + mode] = start + accept + f"""int checkedCount = 0;
        Func<int, bool> match = item => {{ ++checkedCount; {act} }};
        var query = {sequence}.Where(accept).Select(item => {{ ++calls; return item * 10; }});
        {retry}var result = query.Any(match);
        return (tests << 16) ^ (calls << 8) ^ (checkedCount << 1) ^ (result ? 1 : 0);"""
    program, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    program = program.replace("public static void Main()\n    {", """public static void Main()
    {
        Console.WriteLine(new int[2].Where(v => true).Select(v => v).GetType().Name);""")
    return program, names


def prepare(out):
    out.mkdir(parents=True)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}),
                                     encoding="utf-8")
    code, _ = source()
    return build(out / "caller", "WhereSelect", code,
                 "<OutputType>Exe</OutputType><LangVersion>14</LangVersion></PropertyGroup>")


def reference(out, fx, dll):
    _, names = source()
    process = run(out, "reference", ["dotnet", "exec", "--fx-version", "10.0.14", dll])
    require(process.returncode == 0 and Path(process.stderr.decode().strip()).samefile(fx / "System.Linq.dll"),
            "unexpected reference image")
    lines = process.stdout.decode().splitlines()
    require(lines[0] == "ArrayWhereSelectIterator`2", "iterator profile")
    rows = [line.split("\t") for line in lines[1:]]
    require([row[1] for row in rows] == names and all(row[0] == "SumCases" and len(row) == 7 for row in rows),
            "wrong reference rows")
    return {row[1]: list(map(int, row[2:])) for row in rows if row[1] not in PROBES}


def check_span(probe, any_match, empty):
    children = check_call(probe, "0017" if any_match else "000D", "2B000009", LINQ, "06000062")
    sites = [("0003", "0A0000A7", "060006EB"), ("000D", "0A000003", "06000A81"),
             ("0012", "0A0000A8", "06000B35")]
    if empty:
        sites += [("001B", "2B000040", "06008361"), ("0020", "0A0000AA", "06001CDF")]
    else:
        sites += [("002D", "0A0000A7", "060006EB"), ("0037", "0A000003", "06000A81"),
                  ("003C", "0A0000A8", "06000B35")]
    for child, site in zip(children, sites, strict=True):
        check_service(child, *site)


def check_number(items, operation, wide, nullable, overflow=False):
    site, operand, _, _, *methods = SITES[operation]
    if not nullable:
        site = {"zero": "001B", "convert": "0039", "add": "0044"}[operation]
    method = methods[-1 if wide else 0]
    children = check_call(next(items), site, operand, CORE, method, "unwind" if overflow else "return")
    if overflow:
        fault, = children
        require(isinstance(fault, LinkedEvent) and fault.event == "throw" and
                fault.row[1:4] == (CORE, method, "IL_0002"), "wrong overflow origin")


def expected_moves(name, phase):
    # Predicate invocations per successful MoveNext, then per exhausted call.
    if phase == "nested":
        return [1], 1
    if name.endswith("None"):
        return [], 4
    if name == "WhereOnly":
        return ([1, 2] if phase == "first" else [1, 1, 1], 1)
    if name.endswith("Repeat"):
        return ([1, 1, 1] if phase == "first" else [2, 1], 1)
    if name == "AnyEarly" or (name.endswith("Retry") and phase == "first"):
        return [1], 0
    if name.endswith("Overflow") or name == "AnyRetry":
        return [1, 2], 0
    return [1, 2], 1


def consumer(frame, name, phase, dll, counts):
    any_match = name.startswith("Any")
    nullable = name.startswith("Maybe")
    wide = "Long" in name
    overflow = name.endswith("Overflow")
    fault = name.endswith("Retry") and phase == "first"
    empty = name.endswith("Empty")
    outcome = "unwind" if fault or overflow else "return"
    require(frame.row[:2] == ("SumCases::" + name, dll) and frame.outcome == outcome, "wrong terminal outcome")
    if any_match:
        require(frame.row[5:] == ANY and frame.row[4].startswith("2B"), "wrong predicate terminal")
        items = iter(frame.children)
        counts["any"] += 1
    else:
        if nullable:
            method, operand = PUBLIC[False, wide]
        else:
            method, operand = ("0600010E", "2B0000CF") if wide else ("0600010D", "2B0000CE")
        require(frame.row[5:] == (LINQ, method, "System.Linq.Enumerable::Sum"), "wrong Sum")
        helper, = frame.children
        items = iter(check_call(helper, "0001", operand, LINQ, "0600011A" if nullable else "06000112", outcome))
        counts["sum"] += 1
    counts[outcome] += 1
    if not nullable:
        check_span(next(items), any_match, empty)
    if empty and not nullable:
        if any_match:
            check_service(next(items), "0044", "0A000042", "06001CDA")
        else:
            children = check_call(next(items), "0015", "2B000010", LINQ, "06000113")
            check_service(children[-1], "00E9", "0A000042", "06001CDA")
        require(next(items, None) is None, "extra empty span work")
        counts["empty_span"] += 1
        return
    if not any_match:
        check_number(items, "zero", wide, nullable)
    if empty:
        for key in ("open", "move", "dispose"):
            site, operand, _, _, method = SITES[key]
            check_service(next(items), site, operand, method)
        counts["empty_cursor"] += 1
    else:
        fused = name != "WhereOnly"
        if any_match:
            slots = "004E", "0A000043", "0071", "0059", "0A000044", "0080"
        elif nullable:
            slots = "0017", "0A000063", "004F", "0020", "0A000064", "005C"
        else:
            slots = "0028", "0A000043", "0051", "0031", "0A000044", "005E"
        start, open_ref, step, current, current_ref, cleanup = slots
        acquire(next(items), start, open_ref, fused, phase == "second", counts)
        attempts, exhausted = expected_moves(name, phase)
        for index, amount in enumerate(attempts):
            move(next(items), step, name, dll, amount, counts, fused=fused, nested=phase == "nested")
            require(not check_call(next(items), current, current_ref, LINQ, "060001CA"), "wrong current")
            if any_match:
                listener(items, "0063", "0A00004C", name, dll, "match", fault, counts)
                continue
            if nullable:
                check_number(items, "has", wide, True)
                if index == len(attempts) - 1:
                    counts["skipped_null"] += 1
                    continue
                check_number(items, "get", wide, True)
            check_number(items, "convert", wide, nullable)
            check_number(items, "add", wide, nullable, overflow and index == 1)
        if exhausted:
            move(next(items), step, name, dll, exhausted, counts, fused=fused, end=True)
        elif fault and not any_match:
            predicate = "Predicate" in name
            move(next(items), step, name, dll, 1 if predicate else 2, counts,
                 fault="predicate" if predicate else "selector")
        elif overflow:
            counts["overflow"] += 1
        elif not fault:
            counts["early_match"] += 1
        dispose(next(items), cleanup, counts)
    if nullable:
        check_number(items, "truncate", wide, True)
        check_number(items, "ctor", wide, True)
    require(next(items, None) is None, "extra terminal work")


def validate(data, dispatch, managed, dll):
    roots = list(parse_events(managed))
    require(all(isinstance(root, LinkedFrame) for root in roots), "legacy root")
    members = {f.row[4] for f in roots}
    require(len(members) == 10 and all(row[2] != "1002F" for row in dispatch), "missing overload or native LINQ")
    calls = [(r[4], r[5], r[1], r[3]) for r in dispatch if r[2] == "28" and r[3] in members]
    entries = [(r[0], r[2], r[3], r[4]) for r in managed if r[1] == dll and r[-1] == "enter"]
    require(calls == entries and len(calls) == len(roots), "unmatched call site")
    exits = [(r[4], r[5], r[1], r[3], r[2]) for r in dispatch
             if r[0].startswith("System.Linq.Enumerable::") and r[2] in ("20000", "20001")]
    require(exits == [(f.row[0], f.row[2], f.row[3], f.row[6], "20000" if f.outcome == "return" else "20001")
                      for f in roots], "unmatched dispatch exit")
    pending = iter(roots)
    counts = Counter()
    for name in data:
        for _ in INPUTS:
            where = next(pending)
            producer(where, name, dll, counts)
            if name in ("NullSource", "NullPredicate", "NullBoth"):
                continue
            if name != "WhereOnly":
                select = next(pending)
                producer(select, name, dll, counts, select=True)
                require(where.row[2] == select.row[2], "mismatched producer caller")
            if name == "NullSelector":
                continue
            if name == "Nested":
                for _ in range(2):
                    first, second, total = next(pending), next(pending), next(pending)
                    producer(first, name, dll, counts)
                    producer(second, name, dll, counts, select=True)
                    require(first.row[2] == second.row[2] == total.row[2] != where.row[2], "wrong reentry")
                    consumer(total, name, "nested", dll, counts)
                    counts["nested"] += 1
            repeated = name.endswith(("Repeat", "Retry")) or name == "WhereOnly"
            for phase in (("first", "second") if repeated else ("first",)):
                terminal = next(pending)
                require(terminal.row[2] == where.row[2], "terminal caller mismatch")
                consumer(terminal, name, phase, dll, counts)
    require(next(pending, None) is None and counts["open"] == counts["finally_dispose"], "incomplete cleanup")
    return counts


def missing_dependencies(out, hosts, dll, images, data):
    tested = ("IntRepeat", "IntPredicateRetry", "LongRepeat", "LongSelectorRetry",
              "AnyEarly", "AnyRetry", "WhereOnly")
    subset = {name: data[name] for name in tested}
    no_linq, traces = hosts_run(out / "no-linq", hosts, dll, [p for p in images if p.name != "System.Linq.dll"],
                                subset)
    denied = [name for name in tested if name.startswith("Long")]
    verify_host(no_linq, subset, denied, 5, "wide projection requires a linked producer")
    routes, managed = map(read_rows, traces)
    native = Counter(row[3] for row in routes if row[2] == "1002F")
    require(not managed and native == {"00000006": 30, "0000002F": 25, "00000030": 20, "0000001D": 15},
            "unexpected fallback without LINQ")
    no_core, traces = hosts_run(out / "no-core", hosts, dll,
                                [p for p in images if p.name != "System.Private.CoreLib.dll"], subset)
    verify_host(no_core, subset, subset, 5)
    require(not any(map(read_rows, traces)), "executed managed calls without CoreLib")
    return {"legacy": dict(native), "no_linq_rejected": len(denied) * len(INPUTS),
            "no_core_rejected": len(tested) * len(INPUTS)}


def compare(out, fx, hosts, dll):
    images = dependencies(fx)
    data = reference(out, fx, dll)
    result, traces = hosts_run(out / "loaded", hosts, dll, images, data)
    verify_host(result, data)
    dispatch, managed = map(read_rows, traces)
    counts = validate(data, dispatch, managed, digest(dll))
    counts["rows"] = len(data) * len(INPUTS)
    print("PASS Where / Select / Sum / Any", json.dumps(counts))
    missing = missing_dependencies(out, hosts, dll, images, data)
    print("PASS missing dependencies", json.dumps(missing))
    files = [dll, *images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    summary = {"loaded": counts, "missing": missing, "sha256": {str(p): digest(p) for p in files}}
    (out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    options = parser.parse_args()
    out = options.out.resolve()
    compare(out, options.runtime.resolve(), options.hosts.resolve(), prepare(out))


if __name__ == "__main__":
    main()
