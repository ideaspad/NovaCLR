"""Exercise array Select<int,int>().Where(...) including nested enumerator cleanup."""
import argparse
from collections import Counter
import json
from pathlib import Path

from external_cases import build
from linked_events import LinkedEvent, LinkedFrame, parse_events
from migration import require
from sum_cases import INPUTS, PROBES, caller, digest, run
from sum_int64 import CORE, LINQ, SDK, dependencies, hosts_run, read_rows, verify_host
from sum_nullable import SELECT_ROOT, check_call, check_service, validate_constructor
from filter_events import ANY, WHERE
from where_select import check_span, check_number


def source():
    methods = {}
    start = """var a = new int[4];
        a[0] = 1; a[1] = 2; a[2] = 3; a[3] = 4;
        int maps = 0, tests = 0;
        """
    callback = """Func<int, int> map = item =>
        {
            ++maps;
            GC.Collect();
            return item * 10 + (x & 3);
        };
        Func<int, bool> accept = item =>
        {
            ++tests;
            GC.Collect();
            return item >= 20 && item < 40;
        };
        """
    query = "var q = a.Select(map).Where(accept);\n        "
    check = "if (maps != 0 || tests != 0) return -101;\n        "
    result = "return (maps << 20) ^ (tests << 13) ^ qvalue;"
    methods["Repeat"] = start + callback + query + check + """a[3] = 2;
        var first = q.Sum();
        a[2] = 4;
        var second = q.Sum();
        return (maps << 23) ^ (tests << 16) ^ (first << 8) ^ second;"""
    methods["RejectAll"] = start + callback.replace("item >= 20 && item < 40", "false") + query + check + """
        var qvalue = q.Sum();
        """ + result
    methods["Empty"] = start + callback + query.replace("a.Select", "new int[0].Select") + check + """
        var qvalue = q.Sum();
        """ + result
    for stage in ("Selector", "Predicate"):
        count = "maps" if stage == "Selector" else "tests"
        fail = callback.replace(f"++{count};", f"if (++{count} == 3) throw new ArgumentException();")
        methods[stage + "Retry"] = start + fail + query + check + """try { q.Sum(); return -102; }
        catch (ArgumentException) { a[3] = 2; }
        var qvalue = q.Sum();
        """ + result
    methods["Overflow"] = start + """Func<int, int> map = item =>
        {
            if (++maps > 3) throw new InvalidOperationException();
            return item == 2 ? int.MaxValue : item == 3 ? 1 : -1;
        };
        Func<int, bool> accept = item => { ++tests; return item > 0; };
        """ + query + """try { q.Sum(); return -103; }
        catch (OverflowException) { return maps * 10 + tests; }"""
    for mode in ("Early", "Miss", "Retry"):
        match = {"Early": "return item >= 20;", "Miss": "return item == 45;",
                 "Retry": "if (calls == 1) throw new ArgumentException(); return item >= 30;"}[mode]
        listeners = callback
        if mode == "Early":
            listeners = callback.replace("++maps;", "if (++maps > 2) throw new InvalidOperationException();")
        retry = """try { q.Any(match); return -104; }
        catch (ArgumentException) { }
        """ if mode == "Retry" else ""
        methods["Any" + mode] = start + listeners + query + check + f"""int calls = 0;
        Func<int, bool> match = item => {{ ++calls; {match} }};
        {retry}var found = q.Any(match);
        return (maps << 21) ^ (tests << 14) ^ (calls << 1) ^ (found ? 1 : 0);"""
    nested = """if (tests == 1)
            {
                var b = new int[2]; b[0] = 1; b[1] = 2;
                if (b.Select(v => v + 3).Where(v => v > 4).Sum() != 5)
                    throw new InvalidOperationException();
            }
            return item >= 20 && item < 40;"""
    methods["Nested"] = start + callback.replace("return item >= 20 && item < 40;", nested) + query + """
        var qvalue = q.Sum();
        """ + result
    methods["NullPredicate"] = start + """try
        {
            a.Select(v => { ++maps; return v; }).Where((Func<int, bool>)null);
            return -105;
        }
        catch (ArgumentNullException e) { return maps == 0 && tests == 0 && e.ParamName == "predicate" ? 1 : 0; }"""
    methods["NullMatch"] = start + callback + query + """try { q.Any((Func<int, bool>)null); return -106; }
        catch (ArgumentNullException e) { return maps == 0 && tests == 0 && e.ParamName == "predicate" ? 1 : 0; }"""
    program, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    program = program.replace("public static void Main()\n    {", """public static void Main()
    {
        Console.WriteLine(new int[1].Select(v => v).Where(v => true).GetType().Name);""")
    return program, names


def prepare(out):
    out.mkdir(parents=True)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}),
                                     encoding="utf-8")
    return build(out / "caller", "SelectWhere", source()[0],
                 "<OutputType>Exe</OutputType><LangVersion>14</LangVersion></PropertyGroup>")


def reference(out, fx, dll):
    names = source()[1]
    oracle = run(out, "reference", ["dotnet", "exec", "--fx-version", "10.0.14", dll])
    require(oracle.returncode == 0 and Path(oracle.stderr.decode().strip()).samefile(fx / "System.Linq.dll"),
            "reference assembly mismatch")
    lines = oracle.stdout.decode().splitlines()
    require(lines[0] == "IEnumerableWhereIterator`1", "wrong iterator family")
    rows = [line.split("\t") for line in lines[1:]]
    require([row[1] for row in rows] == names and all(row[0] == "SumCases" and len(row) == 7 for row in rows),
            "unexpected reference rows")
    return {row[1]: list(map(int, row[2:])) for row in rows if row[1] not in PROBES}


def null_argument(frame, counts):
    require(frame.outcome == "unwind", "null argument accepted")
    fail, = frame.children
    arg, ctor, event = check_call(fail, "000F", "06000555", LINQ, "06000555", "unwind")
    require(arg.row[5:7] == (LINQ, "0600055E") and arg.outcome == "return", "wrong null argument")
    check_service(ctor, "0006", "0A000657", "06000C95")
    require(event.event == "throw" and event.row[3] == "IL_000B", "wrong null throw")
    counts["null"] += 1


def wrapper(item, clone=False):
    base, = check_call(item, "000C" if clone else "0002", "0A000258", LINQ, "06000366")
    thread, obj = check_call(base, "0001", "0A0001C0", LINQ, "060001DE")
    check_service(thread, "0001", "0A000254", "06000548")
    require(not check_call(obj, "000C", "0A00025E", CORE, "060006ED"), "wrong object constructor")


def producers(select, where, name, dll, counts):
    require(select.row[5:] == SELECT_ROOT and where.row[5:] == WHERE and
            select.row[:3] == where.row[:3] and select.row[:2] == ("SumCases::" + name, dll) and
            select.row[4].startswith("2B") and where.row[4].startswith("2B") and select.outcome == "return",
            "wrong deferred producers")
    flag, source = select.children
    init = check_call(flag, "0066", "0600005D", LINQ, "0600005D")
    require(len(init) == int(not counts["select"]), "wrong initial switch read")
    for cctor in init:
        lookup, = check_call(cctor, "0000", "0400000B", LINQ, "0600014E")
        check_service(lookup, "0007", "0A000001", "06000C0E")
    counts["select"] += 1
    counts["where"] += 1
    if name == "Empty":
        initial = check_call(source, "0086", "2B0000B4", CORE, "060002BC")
        require(len(initial) == int(not counts["empty"]), "wrong empty array initializer count")
        for item in initial:
            require(not check_call(item, "0000", "0A00006D", CORE, "060002F9"), "wrong empty array initializer")
        flag, result = where.children
        require(not check_call(flag, "0026", "0600005D", LINQ, "0600005D"), "switch reinitialized")
        require(not check_call(result, "004D", "2B000035", CORE, "060002BC"), "empty array reinitialized")
        counts["empty"] += 1
    else:
        validate_constructor(source, False)
        if name == "NullPredicate":
            null_argument(where, counts)
            return
        inherited, = where.children
        constructor, = check_call(inherited, "0020", "0A000193", LINQ, "060001D0")
        wrapper(constructor)
        counts["inherited"] += 1
    require(where.outcome == "return", "producer unwound")


def acquire(frame, site, operand, clone, inner, counts):
    event, = check_call(frame, site, operand, LINQ, "060001CD")
    if clone:
        ctor, = check_call(event, "0016", "0A000255", LINQ, "060002B9" if inner else "06000367")
        if inner:
            validate_constructor(ctor, False, True)
        else:
            wrapper(ctor, True)
        counts["inner_clone" if inner else "outer_clone"] += 1
    else:
        check_service(event, "000E", "0A000254", "06000548")
    counts["inner_open" if inner else "outer_open"] += 1


def cleanup(frame, site, close_inner, counts):
    end = site == "005C"
    items = iter(check_call(frame, site, "0A0001C4" if end else "0A000027", LINQ, "06000368"))
    if close_inner:
        require(not check_call(next(items), "000E", "0A000027", LINQ, "060001CC"), "wrong inner cleanup")
        counts["inner_close"] += 1
    require(not check_call(next(items), "001B", "0A0001C4", LINQ, "060001CC"), "missing direct base cleanup")
    require(next(items, None) is None, "extra cleanup")
    counts["natural_end" if end else "finally"] += 1


def listener(items, role, name, dll, nested, fault, counts):
    index, site, operand = {"selector": (0, "0032", "0A000298"), "predicate": (1, "003E", "0A00027F"),
                            "match": (2, "0063", "0A00004C")}[role]
    call, enter, leave = next(items), next(items), next(items)
    check_service(call, site, operand, "06001322")
    marker = "::<" + name + ">b__"
    method = enter.row[7]
    target = marker in method and method.endswith("_" + str(index + 2)) if nested else method.endswith(
        marker + str(index))
    require(isinstance(enter, LinkedEvent) and enter.event == "callback" and enter.row[1:5] == call.row[1:5] and
            enter.row[5] == dll and target and
            leave == LinkedEvent(enter.row, "callback-unwind" if fault else "callback-return"), "wrong callback")
    counts[role] += 1
    if fault:
        counts[role + "_fault"] += 1


def move(frame, name, phase, dll, counts, attempts, first, site, *, end=False, failure=None):
    events = iter(check_call(frame, site, "0A000026", LINQ, "06000369", "unwind" if failure else "return"))
    if first:
        acquire(next(events), "0018", "0A000024", phase == "second", True, counts)
    counts["outer_move"] += 1
    for i in range(attempts):
        fault = failure if i == attempts - 1 else None
        selected = iter(check_call(next(events), "0054", "0A000026", LINQ, "060002BA",
                                   "unwind" if fault == "selector" else "return"))
        counts["inner_move"] += 1
        listener(selected, "selector", name, dll, phase == "inner", fault == "selector", counts)
        require(next(selected, None) is None, "extra inner move work")
        if fault != "selector":
            require(not check_call(next(events), "0031", "0A000025", LINQ, "060001CA"), "wrong inner current")
            listener(events, "predicate", name, dll, phase == "inner", fault == "predicate", counts)
    if end:
        dispose, = check_call(next(events), "0054", "0A000026", LINQ, "060002BA")
        require(not check_call(dispose, "003F", "0A000310", LINQ, "060001CC"), "missing inner end")
        counts["inner_move"] += 1
        cleanup(next(events), "005C", True, counts)
    require(next(events, None) is None, "extra outer move work")


def scenario(name, phase):
    # Each accepted output corresponds to this many deferred input attempts.
    # The tail counts remaining rejections, or None for an early exit.
    if phase == "inner":
        return [2], 0
    if name == "Repeat":
        return ([2, 1, 1] if phase == "first" else [2, 2]), 0
    if name == "RejectAll":
        return [], 4
    if name in ("SelectorRetry", "PredicateRetry"):
        return ([2], None) if phase == "first" else ([2, 1, 1], 0)
    if name == "AnyEarly" or (name == "AnyRetry" and phase == "first"):
        return [2], None
    if name in ("Overflow", "AnyRetry"):
        return [2, 1], None
    return [2, 1], 1


def consumer(frame, name, phase, dll, counts):
    any_match = name.startswith("Any") or name == "NullMatch"
    retry = name.endswith("Retry") and phase == "first"
    overflow = name == "Overflow"
    outcome = "unwind" if retry or overflow or name == "NullMatch" else "return"
    require(frame.row[:2] == ("SumCases::" + name, dll) and frame.outcome == outcome, "wrong terminal result")
    if any_match:
        require(frame.row[5:] == ANY and frame.row[4].startswith("2B"), "wrong predicate terminal")
        counts["any"] += 1
        if name == "NullMatch":
            null_argument(frame, counts)
            return
        items = iter(frame.children)
        start, step, current, finally_site = "004E", "0071", "0059", "0080"
    else:
        require(frame.row[5:] == (LINQ, "0600010D", "System.Linq.Enumerable::Sum"), "wrong sum terminal")
        helper, = frame.children
        items = iter(check_call(helper, "0001", "2B0000CE", LINQ, "06000112", outcome))
        counts["sum"] += 1
        start, step, current, finally_site = "0028", "0051", "0031", "005E"
    check_span(next(items), any_match, name == "Empty")
    if name == "Empty":
        span = check_call(next(items), "0015", "2B000010", LINQ, "06000113")
        check_service(span[-1], "00E9", "0A000042", "06001CDA")
        require(next(items, None) is None, "empty result enumerated")
        return
    if not any_match:
        check_number(items, "zero", False, False)
    acquire(next(items), start, "0A000043", phase == "second", False, counts)
    outputs, tail = scenario(name, phase)
    for i, attempts in enumerate(outputs):
        move(next(items), name, phase, dll, counts, attempts, i == 0, step)
        require(not check_call(next(items), current, "0A000044", LINQ, "060001CA"), "wrong outer current")
        if any_match:
            listener(items, "match", name, dll, False, retry, counts)
        else:
            check_number(items, "convert", False, False)
            check_number(items, "add", False, False, overflow and i == 1)
    if tail is not None:
        move(next(items), name, phase, dll, counts, tail, not outputs, step, end=True)
    elif retry and not any_match:
        move(next(items), name, phase, dll, counts, 1, False, step,
             failure="selector" if name == "SelectorRetry" else "predicate")
    elif overflow:
        counts["overflow"] += 1
    elif not retry:
        counts["early_match"] += 1
    cleanup(next(items), finally_site, tail is None, counts)
    require(next(items, None) is None, "extra terminal work")


def validate(data, dispatch, managed, dll):
    roots = list(parse_events(managed))
    require(all(isinstance(root, LinkedFrame) for root in roots), "unexpected legacy event")
    members = {root.row[4] for root in roots}
    require(len(members) == 4 and all(row[2] != "1002F" for row in dispatch), "unlinked LINQ route")
    calls = [(r[4], r[5], r[1], r[3]) for r in dispatch if r[2] == "28" and r[3] in members]
    entries = [(r[0], r[2], r[3], r[4]) for r in managed if r[1] == dll and r[-1] == "enter"]
    require(entries == calls and len(entries) == len(roots), "unmatched caller")
    exits = [(r[4], r[5], r[1], r[3], r[2]) for r in dispatch
             if r[0].startswith("System.Linq.Enumerable::") and r[2] in ("20000", "20001")]
    require(exits == [(f.row[0], f.row[2], f.row[3], f.row[6], "20000" if f.outcome == "return" else "20001")
                      for f in roots], "unmatched exit")
    pending = iter(roots)
    counts = Counter()
    for name in data:
        for _ in INPUTS:
            select, where = next(pending), next(pending)
            producers(select, where, name, dll, counts)
            if name == "NullPredicate":
                continue
            if name == "Nested":
                first, second, total = next(pending), next(pending), next(pending)
                producers(first, second, name, dll, counts)
                require(first.row[2] == total.row[2] != where.row[2], "wrong nested receiver")
                consumer(total, name, "inner", dll, counts)
                counts["reentry"] += 1
            repeat = name == "Repeat" or name.endswith("Retry")
            for phase in (("first", "second") if repeat else ("first",)):
                total = next(pending)
                require(total.row[2] == where.row[2], "wrong terminal caller")
                consumer(total, name, phase, dll, counts)
    require(next(pending, None) is None and counts["inner_open"] == counts["inner_close"] ==
            counts["outer_open"] == counts["finally"] and counts["inner_clone"] == counts["outer_clone"],
            "incomplete nested cleanup")
    return counts


def missing(out, hosts, dll, images, data):
    names = ("Repeat", "SelectorRetry", "PredicateRetry", "AnyEarly", "AnyRetry", "Empty")
    subset = {name: data[name] for name in names}
    no_linq, paths = hosts_run(out / "no-linq", hosts, dll,
                               [image for image in images if image.name != "System.Linq.dll"], subset)
    verify_host(no_linq, subset)
    raw, linked = map(read_rows, paths)
    legacy = Counter(row[3] for row in raw if row[2] == "1002F")
    require(not linked and legacy == {"00000006": 35, "00000030": 30, "0000002F": 30, "0000001D": 15},
            "unexpected route without LINQ")
    no_core, paths = hosts_run(out / "no-core", hosts, dll,
                               [image for image in images if image.name != "System.Private.CoreLib.dll"], subset)
    verify_host(no_core, subset, subset, 5)
    require(not any(map(read_rows, paths)), "execution without CoreLib")
    return {"legacy": dict(legacy), "without_core_rejected": len(names) * len(INPUTS)}


def compare(out, fx, hosts, dll):
    data = reference(out, fx, dll)
    images = dependencies(fx)
    result, paths = hosts_run(out / "loaded", hosts, dll, images, data)
    verify_host(result, data)
    counts = validate(data, *map(read_rows, paths), digest(dll))
    counts["rows"] = len(data) * len(INPUTS)
    print("PASS reverse projection", json.dumps(counts), flush=True)
    absent = missing(out, hosts, dll, images, data)
    print("PASS dependencies", json.dumps(absent))
    files = [dll, *images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    summary = {"loaded": counts, "missing": absent, "sha256": {str(f): digest(f) for f in files}}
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
