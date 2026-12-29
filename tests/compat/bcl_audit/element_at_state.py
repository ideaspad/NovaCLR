"""Check ElementAt short-circuit, cleanup, interfaces and mutable source identity."""
import argparse
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))

from element_at_index import ROOTS, check_collection, check_linq_error, child, terminal_frames
from linked_events import LinkedEvent
from migration import require
from single_cleanup import CURSOR
from single_predicate import prepare as compile_cases
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, dependencies, hosts_run, read_rows, verify_host


CURSORS = {"First": 0, "Third": 2, "End": 4, "Negative": -1, "Huge": 2147483647, "Throw": 1}


def source():
    methods = {}
    for key, member in (("At", "ElementAt"), ("Default", "ElementAtOrDefault")):
        for case, offset in CURSORS.items():
            replace = case == "Throw"
            methods[key + "Cursor" + case] = f"""var it = new Cursor(x);
        it.Replace = {str(replace).lower()};
        int result;
        try {{ result = it.{member}({offset}); }}
        catch (ArgumentOutOfRangeException e) {{
            result = e.ParamName == "index" ? 500 + e.Message.Length : -152;
        }}
        catch (ArgumentException) {{ result = -720; }}
        return unchecked(result + 1000 * it.Opens + 10000 * it.Moves + 100000 * it.Reads + 1000000 * it.Closes);"""
        for suffix, value in (("Raw", "-1"), ("Index", "^0")):
            methods[key + "Null" + suffix] = f"""IEnumerable<int> q = null;
        try {{ return q.{member}({value}); }}
        catch (ArgumentNullException e) {{ return e.ParamName == "source" ? 601 : -100; }}"""
        for kind, contract in (("Direct", "List<int>"), ("Write", "IList<int>"), ("Read", "IReadOnlyList<int>")):
            methods[key + kind] = f"""var a = new List<int>();
        a.Add(81); a.Add(x); a.Add(24);
        {contract} q = a;
        var it = a.GetEnumerator();
        try {{
            var first = q.{member}(^2);
            if (!it.MoveNext() || it.Current != 81 || q[1] != x) return -180;
            a[1] = ~x;
            GC.Collect();
            var second = q.{member}(1);
            try {{ it.MoveNext(); return -181; }}
            catch (InvalidOperationException e) {{
                return unchecked(first + 37 * second + e.Message.Length);
            }}
        }} finally {{ it.Dispose(); }}"""
        for kind, create in (("EmptyList", "new List<int>()"), ("EmptyArray", "new int[0]")):
            methods[key + kind] = f"""IEnumerable<int> q = {create};
        try {{ return q.{member}(^1); }}
        catch (ArgumentOutOfRangeException e) {{
            return e.ParamName == "index" ? e.Message.Length : -400;
        }}"""
    methods["Filter"] = """var a = new List<int>();
        a.Add(x);
        IEnumerable<int> q = a;
        try { return q.ElementAt(^0); }
        catch (ArgumentOutOfRangeException e) when (a.Count == 1 && e.ParamName == "index") {
            a.Add(~x);
            GC.Collect();
            return q.ElementAt(^1);
        }"""
    methods["Variable"] = """var a = new List<int>();
        a.Add(13); a.Add(x); a.Add(41);
        var index = new Index(x & 3, x < 0);
        return a.ElementAtOrDefault(index);"""
    text, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    return "using System.Collections;\nusing System.Collections.Generic;\n" + text + CURSOR, names


def prepare(out):
    return compile_cases(out, source, "ElementAtState")

SERVICES = {
    "GetEnumerator": ("IL_0005", "0A000043", "0600A411"),
    "MoveNext": ("IL_0022", "0A000026", "0600A147"),
    "get_Current": ("IL_0014", "0A000044", "0600A412"),
    "Dispose": ("IL_002F", "0A000027", "060015A4"),
}


def check_cursor(frame, default, case, dll):
    name = frame.row[0]
    offset = CURSORS[case]
    hit = 0 <= offset < 4
    replace = case == "Throw"
    missing = not hit and not default
    require(frame.row[6] == ROOTS[default][0] and frame.outcome == ("unwind" if missing or replace else "return")
            and len(frame.children) == 1 + missing, name + " cursor wrapper")
    if missing:
        check_linq_error(child(frame, 1, "IL_003E", "06000556", LINQ, "06000556", True))
    if default:
        frame = child(frame, 0, "IL_000E", "2B00003C", LINQ, "0600005A", replace)
        require(len(frame.children) == 1, name + " no indexed operations")
    lookup = child(frame, 0, "IL_0039" if default else "IL_002A", "2B000038", LINQ, "0600005B", replace)
    steps = []
    if offset >= 0:
        steps = ["GetEnumerator"] + ["MoveNext"] * min(5, offset + 1)
        if hit:
            steps.append("get_Current")
        steps.append("Dispose")
    require(len(lookup.children) == 3 * len(steps), name + " extra cursor work")
    for i, step in enumerate(steps):
        site, operand, token = SERVICES[step]
        service, start, close = lookup.children[3 * i:3 * i + 3]
        expected = "callback-unwind" if step == "Dispose" and replace else "callback-return"
        require(all(isinstance(r, LinkedEvent) for r in (service, start, close)) and service.event == "service" and
                service.row[3:7] == (site, operand, CORE, token) and start.event == "callback" and
                start.row[1:5] == service.row[1:5] and start.row[5] == dll and start.row[7] == "Cursor::" + step and
                close.row == start.row and close.event == expected, name + " cursor " + step)
    return len(steps)


def check_version(log, name, default, dll):
    def pair(token):
        return [(token, "enter"), (token, "return")]

    raw, index = ROOTS[default]
    expected = pair("0600A46F") + pair(index) + pair("0600A48F") + pair("0600A490") + pair("0600A44C")
    expected += pair(raw) + [("0600A48F", "enter"), ("06002495", "enter"), ("06002495", "throw"),
                            ("06002495", "unwind"), ("0600A48F", "unwind")] + pair("0600A48E")
    tokens = {t for t, _ in expected}
    actual = [(r[6], r[-1]) for r in log if r[6] in tokens and
              ((r[6] in (raw, index) and r[1] == dll and r[5] == LINQ) or r[5] == CORE)]
    require(actual == expected * len(INPUTS), name + " enumerator version or disposal")


def validate(data, dispatch, managed, dll):
    require(not any(r[2] == "1002F" for r in dispatch), "legacy sequence")
    frames = terminal_frames(dispatch, managed, dll)
    pending = iter(frames)
    callbacks = versions = nulls = 0
    for name in data:
        default = name.startswith("Default")
        log = [r for r in managed if r[0] == "SumCases::" + name]
        version = name.endswith(("Write", "Read", "Direct"))
        if version:
            check_version(log, name, default, dll)
        if name == "Filter":
            expected = [("0600A445", "enter"), ("0600A445", "return"), ("06002452", "enter"),
                        ("06002452", "throw"), ("06002452", "suspend"), ("0600A445", "enter"),
                        ("0600A445", "return"), ("06002452", "resume"), ("06002452", "unwind"),
                        ("0600A445", "enter"), ("0600A445", "return")]
            actual = [(r[6], r[-1]) for r in log if r[5] == CORE and r[6] in ("0600A445", "06002452")]
            require(actual == expected * len(INPUTS), name + " first pass before unwind")
        for x in INPUTS:
            frame = next(pending)
            require(frame.row[0] == "SumCases::" + name, name + " unexpected wrapper")
            if "Cursor" in name:
                callbacks += check_cursor(frame, default, name.split("Cursor", 1)[1], dll)
            elif "Null" in name:
                require(frame.row[6] == ROOTS[default][name.endswith("Index")] and frame.outcome == "unwind" and
                        len(frame.children) == 1, name + " null before index or count")
                check_linq_error(child(frame, 0, "IL_0005", "06000555", LINQ, "06000555", True), True)
                nulls += 1
            elif version or name == "Filter":
                check_collection(frame, default, True, True, not version, False)
                second = next(pending)
                require(second.row[0] == frame.row[0], name + " missing retry")
                check_collection(second, default, not version, not version, False, False)
                versions += version
            elif name == "Variable":
                offset = x & 3
                check_collection(frame, True, True, x < 0, offset == (0 if x < 0 else 3), False)
            else:
                require("Empty" in name, name + " unknown case")
                check_collection(frame, default, True, True, True, name.endswith("Array"))
    require(next(pending, None) is None, "extra state lookup")
    return dict(entries=len(frames), callbacks=callbacks, versions=versions, nulls=nulls)


def check(out, fx, hosts):
    dll, names = prepare(out)
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {k: v for k, v in reference.items() if k not in PROBES}
    result, paths = hosts_run(out / "loaded", hosts, dll, dependencies(fx), data)
    verify_host(result, data)
    print("PASS element state", len(data) * len(INPUTS), validate(data, *map(read_rows, paths), digest(dll)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ("runtime", "hosts", "out"):
        parser.add_argument("--" + argument, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
