"""Check List versions, nested calls, first-pass filters and disposal on both hosts."""
import argparse
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))

from linked_events import parse_events
from migration import require
from single_cleanup import CURSOR
from single_predicate import prepare
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, dependencies, hosts_run, read_rows, verify_host


def source():
    start = """var a = new List<int>(4); a.Add(3); a.Add(x); a.Add(7); a.Add(9);
        IList<int> q = a;
        int count = 0;
        """
    methods = {}
    for endpoint in ("Last", "Single"):
        # Neither terminal uses the caller's open value enumerator. A
        # write still invalidates it before the next external MoveNext.
        methods[endpoint + "Version"] = start + """var e = a.GetEnumerator();
        if (!e.MoveNext()) return -11;
        int found = q.""" + endpoint + """(n => {
            if (++count == 1) { a[1] = 17; GC.Collect(); }
            return n == 17;
        });
        try { e.MoveNext(); return -12; }
        catch (InvalidOperationException ex) {
            return unchecked(found + 100 * count + 1000 * ex.Message.Length);
        }
        finally { e.Dispose(); }"""
        methods[endpoint + "Nested"] = start + """var value = q.""" + endpoint + """(n => {
            ++count;
            var one = new List<int>();
            one.Add(n);
            return a.Last() == 9 && one.SingleOrDefault(8) == n && count == 2;
        });
        return unchecked(count * 100 + value);"""
        methods[endpoint + "Stop"] = start + """return q.""" + endpoint + """OrDefault(n => {
            if (++count == 1) { a.Add(11); a[2] = 50; }
            return count == 1;
        }, -15);"""
    methods["ListFilter"] = start + """try {
            return q.Last(n => { ++count; a.Clear(); GC.Collect(); return false; });
        } catch (ArgumentOutOfRangeException e) when (a.Count == 0 && e.ParamName == "index") {
            a.Add(x); GC.Collect();
            return unchecked(a.Single() + count * 100);
        }"""
    methods["CursorLast"] = """var it = new Cursor(x); it.Replace = false;
        var value = it.Last();
        return value + it.Opens * 10 + it.Reads * 100 + it.Moves * 1000 + it.Closes * 10000;"""
    methods["CursorSingle"] = """var it = new Cursor(x); it.Replace = false;
        try { return it.Single(); }
        catch (InvalidOperationException e) {
            return e.Message.Length + it.Opens * 100 + it.Reads * 1000 + it.Moves * 10000 + it.Closes * 100000;
        }"""
    for endpoint in ("Last", "Single"):
        methods["Dispose" + endpoint] = """var it = new Cursor(x); it.Replace = true;
        try { return it.""" + endpoint + """OrDefault(x); }
        catch (ArgumentException) { return it.Moves * 100 + it.Closes; }"""
    methods["EnumerableAlias"] = """var a = new List<int>(); a.Add(x);
        IEnumerable<int> q = a;
        return unchecked(q.Last() + q.SingleOrDefault() + q.LastOrDefault(y => true));"""
    text, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    return "using System.Collections;\nusing System.Collections.Generic;\n" + text + CURSOR, names


def check_version(log, name):
    terminal = "0600008A" if name.startswith("Last") else "060000FF"

    def pair(token):
        return [(token, "enter"), (token, "return")]

    expected = pair("0600A46F") + pair("0600A48F") + [(terminal, "enter")] + pair("0600A44C")
    expected.extend([(terminal, "return"), ("0600A48F", "enter"), ("06002495", "enter"),
                     ("06002495", "throw"), ("06002495", "unwind"), ("0600A48F", "unwind")])
    expected.extend(pair("0600A48E"))
    tokens = {k for k, _ in expected}
    actual = [(r[6], r[-1]) for r in log if r[6] in tokens and r[5] == (LINQ if r[6] == terminal else CORE)]
    require(actual == expected * len(INPUTS), name + " list version or disposal")


def check_cursor(log, name, dll):
    last = name.endswith("Last")
    replace = name.startswith("Dispose")
    reads = ["MoveNext", "get_Current"] * (4 if last else 1)
    steps = ["GetEnumerator", *reads, "MoveNext", "Dispose"]
    wanted = [("Cursor::" + step, "callback-unwind" if replace and step == "Dispose" else "callback-return")
              for step in steps]
    exits = [(r[7], r[-1]) for r in log if r[5] == dll and r[-1] in ("callback-return", "callback-unwind")]
    require(exits == wanted * len(INPUTS), name + " cursor lifetime")
    # A throwing Dispose exits the finally before the duplicate error.
    duplicate = [r for r in log if r[5:7] == (LINQ, "06000557") and r[-1] == "throw"]
    require(len(duplicate) == (len(INPUTS) if not last and not replace else 0), name + " fault precedence")


def validate(data, dispatch, managed, dll):
    require(not any(r[2] == "1002F" for r in dispatch), "legacy sequence terminal")
    list(parse_events(managed))
    for name in data:
        log = [r for r in managed if r[0] == "SumCases::" + name]
        roots = [r[6] for r in log if r[1] == dll and r[5] == LINQ and r[-1] == "enter"]
        if name.endswith("Version"):
            check_version(log, name)
        elif name.startswith(("Cursor", "Dispose")):
            check_cursor(log, name, dll)
        elif name == "ListFilter":
            expected = [("0600A445", "enter"), ("0600A445", "return"), ("06002452", "enter"),
                        ("06002452", "throw"), ("06002452", "suspend"), ("0600A445", "enter"),
                        ("0600A445", "return"), ("06002452", "resume"), ("06002452", "unwind"),
                        ("0600A445", "enter"), ("0600A445", "return")]
            checks = [(r[6], r[-1]) for r in log if r[5] == CORE and r[6] in ("06002452", "0600A445")]
            require(roots == ["0600008A", "060000FE"] * len(INPUTS) and checks == expected * len(INPUTS),
                    name + " filter lost the throwing frame")
        elif name.endswith("Nested"):
            last = name.startswith("Last")
            wanted = ["0600008A" if last else "060000FF"] + ["06000089", "06000101"] * (2 if last else 4)
            require(roots == wanted * len(INPUTS), name + " nested lookup order")
        elif name.endswith("Stop"):
            last = name.startswith("Last")
            calls = [r for r in log if r[-1] == "callback"]
            require(len(calls) == (1 if last else 4) * len(INPUTS) and
                    roots == ["0600008E" if last else "06000103"] * len(INPUTS), name + " stop order")
        else:
            require(name == "EnumerableAlias" and roots == ["06000089", "06000100", "0600008D"] * len(INPUTS),
                    name + " enumerable alias")


def check(out, fx, hosts):
    dll, names = prepare(out, source, "ListState")
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {k: v for k, v in reference.items() if k not in PROBES}
    result, paths = hosts_run(out / "loaded", hosts, dll, dependencies(fx), data)
    verify_host(result, data)
    validate(data, *map(read_rows, paths), digest(dll))
    print("PASS List state", len(data) * len(INPUTS))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ("runtime", "hosts", "out"):
        parser.add_argument("--" + argument, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
