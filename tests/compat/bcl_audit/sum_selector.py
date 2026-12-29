"""Differential checks for Enumerable.Sum<int>(IEnumerable<int>, Func<int,int>).

Run from the repository root with .NET 10.0.14 on Windows x64 and SDK 10.0.403.
Both hosts in --hosts must use the same build and libraries.
"""
import argparse
from collections import Counter
import json
from pathlib import Path

from external_cases import build
from filter_events import WHERE, acquire, check_call, dispose, move, producer
from migration import require
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, NAME, SDK, dependencies, hosts_run, read_rows, verify_host
from linked_events import LinkedEvent, LinkedFrame, parse_events


SUPPORT = r"""
using System.Collections;
using System.Collections.Generic;

sealed class Numbers : IEnumerable<int>, IEnumerator<int>
{
    int index;
    readonly int mode;

    public Numbers(int code) { mode = code; }
    public IEnumerator<int> GetEnumerator() { SumCases.Record(1); return this; }
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    public bool MoveNext() { SumCases.Record(2); return ++index <= 3; }
    public int Current { get { SumCases.Record(3); return index; } }
    object IEnumerator.Current => Current;
    public void Reset() => throw new NotSupportedException();

    public void Dispose()
    {
        SumCases.Record(5);
        if (mode == 2) throw new InvalidOperationException();
    }
}
"""

SHARED = r"""
    static int trace;
    public static void Record(int code) => trace = unchecked(trace * 7 + code);
    static int Identity(int value) => value;
    static int Observe(int value) { Record(6); return -value; }
    static bool Positive(int value) => value > 0;
    static int Fault(int value) => throw new ArgumentException();

    static int Nested(int value)
    {
        var inner = new int[2];
        inner[0] = value;
        inner[1] = -1;
        return inner.Sum(new Func<int, int>(Identity));
    }
"""


def source():
    array = """var a = new int[3];
        a[0] = 1;
        a[1] = 2;
        a[2] = -3;"""
    methods = {
        "DelegateChain": array + """
        trace = 1;
        var action = new Func<int, int>(Observe);
        action += Identity;
        return a.Sum(action) ^ trace;""",
        "ChainFault": array + """
        trace = 1;
        var action = new Func<int, int>(Observe);
        action += Fault;
        action += Observe;
        try { return a.Sum(action); }
        catch (ArgumentException) { return trace; }""",
        "NestedFailure": array + """
        try
        {
            return a.Sum(v =>
            {
                var b = new int[1];
                b[0] = v ^ x;
                return b.Sum(new Func<int, int>(Fault));
            });
        }
        catch (ArgumentException) { return x; }""",
        "StaticLambda": array + """
        a[2] = x;
        return a.Sum(static v => v & 65535);""",
        "Deferred": array + """
        return a.Where(new Func<int, bool>(Positive)).Sum(v => (x + v) & 255);""",
        "List": """var values = new List<int>();
        values.Add(9);
        values.Add(7);
        return values.Sum(v => (x ^ v) & 255);""",
        "NestedCapture": array + """
        int calls = 0;
        int result = a.Sum(v =>
        {
            var b = new int[2];
            b[0] = v;
            b[1] = x;
            return b.Sum(w => { ++calls; return (v ^ w) & 255; });
        });
        return result ^ (calls << 21);""",
        "Empty": "return new int[0].Sum(new Func<int, int>(Fault));",
        "IdentitySum": array + """
        a[0] = x;
        a[1] = 0;
        a[2] = 0;
        return a.Sum(new Func<int, int>(Identity));""",
        "NullSelector": """try { return Enumerable.Sum(new int[0], (Func<int, int>)null); }
        catch (ArgumentNullException e) { return e.ParamName == "selector" ? 3 : 4; }""",
        "BothNull": """try { return Enumerable.Sum((int[])null, (Func<int, int>)null); }
        catch (ArgumentNullException e) { return e.ParamName == "source" ? 5 : 6; }""",
        "Closure": array + """
        int calls = 0;
        int sum = a.Sum(v => { ++calls; return (v ^ x) & 65535; });
        return sum ^ (calls << 19);""",
        "CaptureArray": array + """
        int sum = a.Sum(v => { a[2] = x & 15; GC.Collect(); return v; });
        return sum ^ (a[2] << 20);""",
        "Reenter": array + """
        a[0] = x & 255;
        return a.Sum(new Func<int, int>(Nested));""",
        "Overflow": array + """
        a[0] = x;
        a[1] = x >= 0 ? 1 : -1;
        try { return a.Sum(new Func<int, int>(Identity)); }
        catch (OverflowException e) { return e.HResult; }""",
        "Recovery": array + """
        try { return a.Sum(new Func<int, int>(Fault)); }
        catch (ArgumentException) { return a.Sum(new Func<int, int>(Identity)); }""",
    }
    for name, mode in (("Cursor", 0), ("CallbackFault", 1), ("MaskedFault", 2)):
        methods[name] = f"""trace = 1;
        int result;
        try
        {{
            result = Enumerable.Sum(new Numbers({mode}), v =>
            {{
                Record(4);
                if ({mode} != 0 && v == 2) throw new ArgumentException();
                return (v ^ x) & 255;
            }});
        }}
        catch (ArgumentException) {{ result = 21; }}
        catch (InvalidOperationException) {{ result = 23; }}
        return result ^ trace;"""
    text, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    text = text.replace("public static class SumCases", SUPPORT + "\npublic static class SumCases")
    return text.replace("    public static int Accelerated", SHARED + "    public static int Accelerated"), names


def prepare(out, fx):
    out.mkdir(parents=True)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}),
                                     encoding="utf-8")
    code, names = source()
    dll = build(out / "caller", "SumSelector", code,
                "<OutputType>Exe</OutputType><LangVersion>14</LangVersion></PropertyGroup>")
    data = oracle(out, "default", dll, names, fx / "System.Linq.dll")
    return dll, {n: data[n] for n in names if n not in PROBES}


ROOT = LINQ, "0600011B", NAME
INNER = "IL_0002", "2B0000DF", LINQ, "06000120", NAME
NATIVE = "1002F", "00000021"
CURSORS = {"Cursor", "CallbackFault", "MaskedFault"}
NULLS = {"NullSelector": "IL_000F", "BothNull": "IL_0005"}
NESTED = {"Reenter": 3, "NestedCapture": 3, "NestedFailure": 1}
SERVICES = {
    "GetEnumerator": ("IL_0021", "0A000043", "0600A411", "System.Collections.Generic.IEnumerable`1"),
    "MoveNext": ("IL_0050", "0A000026", "0600A147", "System.Collections.IEnumerator"),
    "get_Current": ("IL_002A", "0A000044", "0600A412", "System.Collections.Generic.IEnumerator`1"),
    "Invoke": ("IL_0033", "0A000068", "06001322", "System.Func`2"),
    "Dispose": ("IL_005D", "0A000027", "060015A4", "System.IDisposable"),
}
NUMBERS = {
    "zero": ("IL_0014", "0A000165", "060016AE"),
    "checked": ("IL_0038", "2B000011", "060016B0"),
    "add": ("IL_0043", "0A000069", "0600167F"),
    "truncate": ("IL_0064", "2B0000E4", "060016B2"),
}


def expected(data):
    # parse_events emits completed nested roots before their containing invocation.
    for name in data:
        for x in INPUTS:
            for _ in range(NESTED.get(name, 0)):
                yield name, x, "nested", name == "NestedFailure"
            if name == "Recovery":
                yield name, x, "fault", True
            fail = name in NULLS or name in ("ChainFault", "CallbackFault", "MaskedFault", "NestedFailure")
            fail |= name == "Overflow" and x in (-2147483648, 2147483647)
            yield name, x, "outer", fail


def validate_frame(root, name, x, phase, fail, dll, totals):
    context = f"{name}({x}) {phase}"
    require(root.row[0] == "SumCases::" + name and root.row[1] == dll and root.row[5:] == ROOT, context)
    require((root.outcome == "unwind") == fail, context + " wrong outcome")
    totals[root.outcome] += 1
    totals[phase] += 1
    body, = root.children
    require(isinstance(body, LinkedFrame) and body.row[3:] == INNER and body.outcome == root.outcome, context)
    if name in NULLS:
        helper, = body.children
        require(isinstance(helper, LinkedFrame) and helper.outcome == "unwind" and
                helper.row[3:7] == (NULLS[name], "06000555", LINQ, "06000555"), context)
        names, constructor, thrown = helper.children
        require(isinstance(names, LinkedFrame) and names.row[6] == "0600055E" and names.outcome == "return"
                and constructor.event == "service" and constructor.row[5:7] == (CORE, "06000C95")
                and thrown.event == "throw" and thrown.row[1:4] == (LINQ, "06000555", "IL_000B"), context)
        totals[name] += 1
        return

    steps = iter(body.children)

    def step():
        item = next(steps, None)
        require(item is not None, context + " truncated execution")
        return item

    def number(op, fault=False):
        item = step()
        site, operand, definition = NUMBERS[op]
        require(isinstance(item, LinkedFrame) and item.row[3:7] == (site, operand, CORE, definition)
                and item.outcome == ("unwind" if fault else "return"), context + " wrong " + op)
        if fault:
            thrown, = item.children
            require(op == "add" and thrown.event == "throw" and
                    thrown.row[1:4] == (CORE, definition, "IL_0002"), context + " unexpected fault")
            totals["overflow"] += 1
        elif op in ("checked", "truncate"):
            children = [(c.row[5], c.row[6], c.outcome) for c in item.children if isinstance(c, LinkedFrame)]
            require(children == [(CORE, "06000A81", "return")] * 2 + [(CORE, "06000B35", "return")],
                    context + " wrong generic conversion")
        totals[op] += 1

    def callback(label, fault=False):
        enter, leave = step(), step()
        require(isinstance(enter, LinkedEvent) and isinstance(leave, LinkedEvent) and enter.event == "callback"
                and leave.event == ("callback-unwind" if fault else "callback-return")
                and enter.row == leave.row and enter.row[5] == dll, context + " wrong callback")
        actual = enter.row[7]
        if label == "lambda":
            require(actual.startswith("SumCases+<>c") and f"::<{name}>b__" in actual, context + " wrong lambda")
            if name == "NestedCapture":
                require(actual.endswith("b__1" if phase == "nested" else "b__0"), context + " wrong closure")
        else:
            require(actual == label, context + " wrong listener")
        totals["callbacks"] += 1
        totals["callback_unwinds"] += int(fault)

    def service(op, end=False):
        item = step()
        if name == "Deferred" and op != "Invoke":
            site, operand, _, _ = SERVICES[op]
            if op == "GetEnumerator":
                acquire(item, site[3:], operand, False, False, totals)
            elif op == "get_Current":
                require(not check_call(item, site[3:], operand, LINQ, "060001CA"), "filter current")
            elif op == "MoveNext":
                move(item, site[3:], name, dll, 1, totals, fused=False, end=end)
            else:
                require(op == "Dispose", "unexpected filter slot")
                dispose(item, site[3:], totals)
            return
        site, operand, definition, owner = SERVICES[op]
        require(isinstance(item, LinkedEvent) and item.event == "service" and
                item.row[3:] == (site, operand, CORE, definition, owner + "::" + op), context + " wrong " + op)
        totals[op] += 1
        if name in CURSORS and op != "Invoke":
            callback("Numbers::" + op, name == "MaskedFault" and op == "Dispose")

    count = 3
    if name == "Empty":
        count = 0
    elif phase == "fault" or name in ("NestedFailure", "ChainFault"):
        count = 1
    elif phase == "nested" or name in ("List", "Deferred") or fail:
        count = 2
    number("zero")
    service("GetEnumerator")
    for index in range(count):
        service("MoveNext")
        service("get_Current")
        service("Invoke")
        throwing = fail and index == count - 1
        if name in ("DelegateChain", "ChainFault"):
            callback("SumCases::Observe")
        if phase == "fault" or name == "ChainFault" or (name == "NestedFailure" and phase == "nested"):
            listener = "SumCases::Fault"
        elif name == "Reenter" and phase == "outer":
            listener = "SumCases::Nested"
        elif name in ("DelegateChain", "Reenter", "IdentitySum", "Recovery", "Overflow"):
            listener = "SumCases::Identity"
        else:
            listener = "lambda"
        callback(listener, throwing and name != "Overflow")
        if not throwing or name == "Overflow":
            number("checked")
            number("add", throwing)
    if not fail:
        service("MoveNext", end=True)
    service("Dispose")
    if not fail:
        number("truncate")
    require(next(steps, None) is None, context + " extra sequence work")


def validate(data, dispatch, managed, dll):
    all_frames = list(parse_events(managed))
    require(all(isinstance(f, LinkedFrame) for f in all_frames), "unexpected legacy root")
    roots = [f for f in all_frames if f.row[5:] == ROOT]
    producers = [f for f in all_frames if f.row[5:] == WHERE]
    require(len(producers) == len(INPUTS) * int("Deferred" in data), "wrong Where count")
    other = [f for f in all_frames if f.row[5:] not in (ROOT, WHERE)]
    # The two null checks compare ParamName inside the handler. Both
    # String equality and the list setup execute before returning to our host.
    additional = {
        "List": (("IL_0015", "0600A450", "System.Collections.Generic.List`1::Add"),
                 ("IL_001C", "0600A450", "System.Collections.Generic.List`1::Add")),
        "NullSelector": (("IL_0019", "06000989", "System.String::op_Equality"),),
        "BothNull": (("IL_0014", "06000989", "System.String::op_Equality"),),
    }
    expected_other = [("SumCases::" + name, dll, site, CORE, token, target, "return")
                      for name in data for _ in INPUTS for site, token, target in additional.get(name, ())]
    require([(f.row[0], f.row[1], f.row[3], *f.row[5:], f.outcome) for f in other] == expected_other,
            "wrong list setup or exception parameter comparison")
    members = {f.row[4] for f in roots}
    require(len(members) == 1 and next(iter(members)).startswith("2B"), "expected selector MethodSpec")
    member = next(iter(members))
    calls = [(r[4], r[5], r[1]) for r in dispatch if r[2:4] == ("28", member)]
    entries = [(r[0], r[2], r[3]) for r in managed if r[5:8] == ROOT and r[-1] == "enter"]
    require(calls == entries and not any(r[2:4] == NATIVE for r in dispatch), "native SumSelect or wrong site")
    exits = [(r[4], r[5], r[1], r[2]) for r in dispatch if r[0] == NAME and r[2] in ("20000", "20001")]
    require(exits == [(f.row[0], f.row[2], f.row[3], "20000" if f.outcome == "return" else "20001")
                      for f in roots], "wrong dispatch exits")
    # A nested root must execute inside its actual listener, once per callback.
    listeners = []
    for row in managed:
        if row[1:4] == (LINQ, "06000120", "IL_0033") and row[-1].startswith("callback"):
            if row[-1] == "callback":
                listeners.append([row, 0])
            else:
                parent, count = listeners.pop()
                name = parent[0].split("::")[-1]
                require(count == int(name in NESTED and not listeners), name + " wrong reentry")
        elif row[5:8] == ROOT and row[-1] == "enter" and listeners:
            require(row[2] == listeners[-1][0][6], "wrong nested caller")
            listeners[-1][1] += 1
    require(not listeners, "open listener")
    totals = Counter()
    filtered = [f for f in roots if f.row[0] == "SumCases::Deferred"]
    for frame, result in zip(producers, filtered, strict=True):
        producer(frame, "Deferred", dll, totals)
        require(frame.row[2] == result.row[2] and frame.row[3] < result.row[3], "wrong deferred caller")
    sites = [(r[4], r[5], r[1], r[3]) for r in dispatch if r[2] == "28" and
             r[3] in {frame.row[4] for frame in producers}]
    require(sites == [(f.row[0], f.row[2], f.row[3], f.row[4]) for f in producers] and
            not any(r[2:4] == ("1002F", "0000002F") for r in dispatch), "native or unmatched Where")
    for root, case in zip(roots, expected(data), strict=True):
        validate_frame(root, *case, dll, totals)
    return member, dict(totals)


def run_cases(out, fx, hosts):
    images = dependencies(fx)
    dll, data = prepare(out, fx)
    result, traces = hosts_run(out / "loaded", hosts, dll, images, data)
    verify_host(result, data)
    member, totals = validate(data, *(read_rows(tr) for tr in traces), digest(dll))
    # No System.Linq implementation. Keep legacy execution separate from the
    # managed evidence and test that local enumeration is not silently imitated.
    subset = {n: data[n] for n in ("Empty", "Closure", "NestedCapture", "Reenter", "Recovery", "Cursor")}
    legacy, traces = hosts_run(out / "missing", hosts, dll,
                               [i for i in images if i.name != "System.Linq.dll"], subset)
    verify_host(legacy, subset, ("Cursor",))
    ops, events = (read_rows(tr) for tr in traces)
    fallback = sum(1 for n, *_ in expected(subset) if n != "Cursor")
    require(not events and sum(r[2:4] == NATIVE for r in ops) == fallback and
            sum(r[2:4] == ("28", member) for r in ops) == fallback, "unexpected missing-assembly path")
    denied = {"Empty": data["Empty"]}
    missing_core, traces = hosts_run(out / "missing-core", hosts, dll,
                                     [i for i in images if i.name != "System.Private.CoreLib.dll"], denied)
    verify_host(missing_core, denied, ("Empty",), 5)
    require(not read_rows(traces[1]) and all(r[2:4] != NATIVE for r in read_rows(traces[0])),
            "incomplete dependency set entered Sum")
    files = [dll, *images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    summary = {"rows": len(data) * len(INPUTS), "selector": member, "loaded": totals,
               "legacy_calls": fallback, "sha256": {str(p): digest(p) for p in files}}
    (out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print(f"PASS {summary['rows']} selector rows, selector {member}, {fallback} legacy calls")
    print(json.dumps(totals))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    options = parser.parse_args()
    run_cases(options.out.resolve(), options.runtime.resolve(), options.hosts.resolve())


if __name__ == "__main__":
    main()
