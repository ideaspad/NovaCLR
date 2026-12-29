"""Compare public range calls, including filtered exceptions, on both hosts.

Run with --hosts DIR --runtime FX --out NEW. Optional --baseline OLD selects
the earlier InsertRange-only managed route. Optional --ablated DIR selects
the same build with both native range registrations removed.
"""
import argparse
from collections import Counter
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture, parse_events
from list_add import COLLECTIONS
from list_add_linked import LIST, reference
from migration import require

FAST = ("List", "Array", "Self", "SelfSpare", "Empty", "Null")
BASE = ("Collect", "EmptyStream", "Fresh", "Open", "Move", "Read", "Dispose", "Mask", "Reenter")
CURSORS = tuple(prefix + name for prefix in ("Append", "Insert") for name in BASE)
OTHER = ("BadIndex", "NoTarget", "Memory", "InsertMemory", "Partial", "Filtered", "NoThrow",
         "BadSource", "BadRead", "BadClose")
NAMES = FAST + CURSORS + OTHER
SRC = r"""
using System;
using System.Collections;
using System.Collections.Generic;
sealed class Probe : IEnumerable<int>, IEnumerator<int> {
    readonly int first;
    readonly int mode;
    int moves;
    public Probe(int x, int m) { first = x; mode = m; }
    public IEnumerator<int> GetEnumerator() {
        Entry.Note(1);
        if (mode == 3) throw new ArgumentException();
        if (mode == 2) return new Probe(first, 0);
        return this;
    }
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    public bool MoveNext() {
        Entry.Note(2);
        ++moves;
        if (moves == 2 && (mode == 4 || mode == 7)) throw new ArgumentException();
        return mode != 1 && moves <= 3;
    }
    public int Current {
        get {
            Entry.Note(3);
            if (mode == 5 && moves == 2) throw new ArgumentException();
            if (mode == 8 && moves == 2) {
                var copy = new List<int>();
                copy.AddRange(new Probe(first, 0));
                return copy[2];
            }
            return moves == 1 ? first : moves == 2 ? ~first : 37;
        }
    }
    object IEnumerator.Current => Current;
    public void Reset() => throw new NotSupportedException();
    public void Dispose() {
        Entry.Note(4);
        if (mode == 6 || mode == 7) throw new InvalidOperationException();
    }
}
sealed class HeapProbe : IEnumerable<int>, IEnumerator<int> {
    readonly int first;
    int moves;
    public HeapProbe(int x) => first = x;
    public IEnumerator<int> GetEnumerator() {
        GC.Collect();
        return new HeapProbe(first);
    }
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    public bool MoveNext() { GC.Collect(); return ++moves <= 2; }
    public int Current { get { GC.Collect(); return first + moves; } }
    object IEnumerator.Current => Current;
    public void Reset() => throw new NotSupportedException();
    public void Dispose() { GC.Collect(); }
}
public static class Entry {
    static int state;
    public static void Note(int value) { state = state * 7 + value; }
    static bool Mark() { Note(5); return true; }
    public static int List(int x) {
        var a = new List<int>(2) { x, 11 };
        var b = new List<int>(5) { ~x, 3, 17 };
        var e = a.GetEnumerator();
        a.AddRange(b);
        try { e.MoveNext(); return -2; }
        catch (InvalidOperationException) {
            return a[0] + a[1] * 5 + a[2] * 7 + a[3] * 11 + a[4] * 13 + a.Count + a.Capacity + b[1];
        }
    }
    public static int Array(int x) {
        var a = new List<int>(8) { x, 11 };
        a.AddRange(new int[] { ~x, 3, 17, 43, x+1 });
        return a[0] + a[1] * 5 + a[2] * 7 + a[3] * 11 + a[4] * 13 + a[5] * 17 + a[6] * 19 + a.Count + a.Capacity;
    }
    public static int Self(int x) {
        var a = new List<int>(3) { x, ~x, 11 };
        a.AddRange(a);
        return a[0] + a[1] * 5 + a[2] * 7 + a[3] * 11 + a[4] * 13 + a[5] * 17 + a.Count + a.Capacity;
    }
    public static int SelfSpare(int x) {
        var a = new List<int>(9) { x, ~x, 11 };
        a.AddRange(a);
        return a[0] + a[1] * 5 + a[2] * 7 + a[3] * 11 + a[4] * 13 + a[5] * 17;
    }
    public static int Empty(int x) {
        var a = new List<int>(1) { x };
        var e = a.GetEnumerator();
        a.AddRange(new int[0]);
        return e.MoveNext() ? e.Current + a.Capacity : -2;
    }
    public static int Null(int x) {
        var a = new List<int>(1) { x };
        try { a.AddRange(null); return -2; }
        catch (ArgumentNullException e) { return e.ParamName == "collection" ? e.Message.Length : -3; }
    }
    CASES
    public static int BadIndex(int x) {
        state = 0;
        var a = new List<int>();
        try { a.InsertRange(-1, new Probe(x, 3)); return -2; }
        catch (ArgumentOutOfRangeException e) { return e.ParamName == "index" ? state : -3; }
    }
    public static int NoTarget(int x) {
        state = 0;
        List<int> a = null;
        try { a.AddRange(new Probe(x, 3)); return -2; }
        catch (NullReferenceException) { return state; }
    }
    public static int Memory(int x) {
        var a = new List<int>(1) { x };
        a.AddRange(new HeapProbe(x));
        return a[0] + a[1] * 3 + a[2] * 7;
    }
    public static int InsertMemory(int x) {
        var a = new List<int>(1) { x };
        a.InsertRange(0, new HeapProbe(x));
        return a[0] + a[1] * 3 + a[2] * 7;
    }
    public static int Partial(int x) {
        state = 0;
        var a = new List<int>(2) { 7, 17 };
        var e = a.GetEnumerator();
        try { a.InsertRange(1, new Probe(x, 5)); return -2; }
        catch (ArgumentException) {
            try { e.MoveNext(); return -3; }
            catch (InvalidOperationException) { return a[0] + 5 * a[1] + 7 * a[2] + a.Count + state; }
        }
    }
    public static int Filtered(int x) {
        state = 0;
        var a = new List<int>();
        try { a.AddRange(new Probe(x, 4)); return -2; }
        catch (ArgumentException) when (Mark()) { return state + a[0]; }
    }
    public static int NoThrow(int x) {
        state = 0;
        var a = new List<int>();
        a.AddRange(new Probe(x, 0));
        return a[0] + a[1] * 7 + a[2] * 11 + state;
    }
    public static int BadSource(int x) {
        var a = new List<int>();
        a.AddRange(new Probe(x, 3));
        return -1;
    }
    public static int BadRead(int x) {
        var a = new List<int>();
        a.InsertRange(0, new Probe(x, 5));
        return -1;
    }
    public static int BadClose(int x) {
        var a = new List<int>();
        a.AddRange(new Probe(x, 7));
        return -1;
    }
    public static void Main() {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int,int>[] { METHODS }) {
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", System.Array.ConvertAll(inputs, x => {
                try { return run(x); }
                catch (ArgumentException) when (run == BadSource || run == BadRead) { return 0; }
                catch (InvalidOperationException) when (run == BadClose) { return 0; }
                catch (ArgumentException) when (run == BadClose) { throw new Exception("missing replacement"); }
            })));
        }
    }
}
"""


def source():
    methods = []
    for name in CURSORS:
        append = name.startswith("Append")
        mode = BASE.index(name[6:])
        invoke = "AddRange(" if append else "InsertRange(1, "
        methods.append(f"""public static int {name}(int x) {{
        state = 0;
        var a = new List<int>(2) {{ 7, 11 }};
        int result = 0;
        try {{ a.{invoke}new Probe(x, {mode})); }}
        catch (ArgumentException) {{ result = 13; }}
        catch (InvalidOperationException) {{ result = 29; }}
        for (int i = 0; i < a.Count; ++i) result = result * 31 + a[i];
        return result + state + a.Capacity;
    }}""")
    return SRC.replace("CASES", "\n    ".join(methods)).replace("METHODS", ", ".join(NAMES))


APPEND = LIST + "AddRange"
INSERT = LIST + "InsertRange"
TARGETS = {APPEND: "0600A453", INSERT: "0600A47A"}
ORIGINS = {
    "BadSource": ("06000002", "0014", "ArgumentException", "GetEnumerator"),
    "BadRead": ("06000005", "001D", "ArgumentException", "get_Current"),
    "BadClose": ("06000008", "001D", "InvalidOperationException", "Dispose"),
}
# Relative IL, operand, physical service and callback slot.
SLOTS = {
    "O": (0x6F, 0xD9, "0A00026B", "0600A411", "GetEnumerator", 2),
    "M": (0x84, 0xF4, "0600A147", "0600A147", "MoveNext", 4),
    "C": (0x79, 0xE9, "0A000828", "0600A412", "get_Current", 5),
    "D": (0x91, 0x101, "060015A4", "060015A4", "Dispose", 8),
}


def scenario(name):
    if name in CURSORS:
        return name[6:]
    return {"Partial": "Read", "Filtered": "Move", "BadSource": "Open", "BadRead": "Read",
            "BadClose": "Mask"}.get(name, name)


def cursor(frame, caller, name, nested):
    # Each symbol denotes an actual user call. Lowercase denotes unwind.
    mode = "Collect" if nested else scenario(name)
    heap = name in ("Memory", "InsertMemory")
    path = {"EmptyStream": "OMD", "Open": "o", "Move": "OMCPmD", "Read": "OMCPMcD",
            "Dispose": "OMCPMCPMCPMd", "Mask": "OMCPmd"}.get(mode)
    if not path:
        path = "O" + "MCP" * (2 if heap else 3) + "MD"
    require(frame.outcome == ("unwind" if path != path.upper() else "return"), name + " wrong unwind")
    append = frame.row[7] == APPEND
    steps = [e for e in frame.events() if e.row[1:3] == (CORE, frame.row[6])]
    pos = 0
    for symbol in path:
        if symbol == "P":
            site = ("IL_007E", "0A0012BD", CORE, "0600A450", LIST + "Add") if append else (
                "IL_00EE", "0A002061", CORE, "0600A478", LIST + "Insert")
            require([(e.event, e.row[3:]) for e in steps[pos:pos + 2]] ==
                    [("enter", site), ("return", site)], name + " wrong managed insertion")
            pos += 2
            continue
        il_a, il_i, operand, service, slot, rid = SLOTS[symbol.upper()]
        invoke, begin, end = steps[pos:pos + 3]
        il = f"IL_{il_a if append else il_i:04X}"
        require(invoke.event == "service" and invoke.row[3:7] == (il, operand, CORE, service) and
                invoke.row[7].endswith("::" + slot), name + " wrong iterator service")
        token = f"{0x06000000 + rid + (8 if heap else 0):08X}"
        require(begin.event == "callback" and begin.row == end.row and begin.row[:5] == invoke.row[:5] and
                begin.row[5:] == (caller, token, ("HeapProbe" if heap else "Probe") + "::" + slot) and
                end.event == ("callback-unwind" if symbol.islower() else "callback-return"),
                name + " wrong callback pairing")
        pos += 3
    require(pos == len(steps), name + " unexpected iteration")


def fast(frame, name):
    events = list(frame.events())[1:-1]
    require(all(e.row[1] == e.row[5] == CORE for e in events), name + " wrong image")
    calls = [e for e in events if e.event == "enter"]
    array = name in ("Array", "Empty")
    growing = name in ("List", "Self")
    want = [("IL_0015", "06000311" if array else "0600A445")]
    if growing:
        want.append(("IL_003A", "0600A461"))
    if name != "Empty":
        want.append(("IL_004C", "06000310" if array else "0600A45F"))
    require(frame.outcome == "return" and [(e.row[3], e.row[6]) for e in calls if e.row[2] == frame.row[6]] ==
            want, name + " wrong collection dispatch")
    copies = [e.row[6] for e in calls if e.row[7] == "System.Array::Copy"]
    require(copies == (["0600027E"] if growing else []) + ([] if name == "Empty" else ["0600027F"]) and
            sum(e.row[6] == "06001EAB" for e in calls) == len(copies), name + " wrong managed copy")


def native(trace):
    return [r for r in trace if r[2] == "100B8" and r[3] in ("0000000C", "0000000E")]


def check(hosts, fx, out, caller, label, names, oracle):
    values, trace, frames = capture(hosts, fx, out, caller, label, names, oracle)
    require(not native(trace), label + " reached native range")
    caller_hash = digest(caller)
    log = (out / (label + ".priority_plain.log")).read_text(encoding="utf-8")
    for name in names:
        if name in ORIGINS:
            token, il, reason, orig = ORIGINS[name]
            origin = f"0x{token} IL_{il}: System.{reason} [ListRanges.dll!Probe.{orig}]"
            require(log.count(origin) == len(INPUTS), "wrong exception site " + name)
        for x, expected in zip(INPUTS, oracle[name], strict=True):
            want = (-2147483648, 6) if name in ORIGINS else (expected, 0)
            require(values[name, x] == want and (name not in ORIGINS or expected == 0), name + " mismatch")
    roots = [f for f in frames if f.row[7] in TARGETS]
    wanted = Counter({"Entry::" + name: len(INPUTS) * (2 if name.endswith("Reenter") else 1)
                      for name in names if name != "NoTarget"})
    require(Counter(f.row[0] for f in roots) == wanted, label + " missing range calls")
    inner = Counter()
    for f in roots:
        name = f.row[0][7:]
        nested = f.row[2] == "06000005"
        if nested:
            inner[name] += 1
        insert = name.startswith("Insert") or name in ("BadIndex", "Partial", "BadRead")
        key = INSERT if insert and not nested else APPEND
        require(f.row[1] == caller_hash and f.row[4].startswith("0A") and
                f.row[5:] == (CORE, TARGETS[key], key), name + " wrong range binding")
        if name in ("Null", "BadIndex"):
            expected = ("06002473", "IL_000B") if name == "Null" else ("06002453", "IL_0008")
            require(f.outcome == "unwind" and [e.row[2:4] for e in f.events() if e.event == "throw"] ==
                    [expected] and not any(e.event == "callback" for e in f.events()), name + " guard order")
        elif name in FAST:
            fast(f, name)
        else:
            cursor(f, caller_hash, name, nested)
    require(inner == Counter({n: len(INPUTS) for n in names if n.endswith("Reenter")}), "missing reentry")
    calls = sum(e.event == "callback" for f in roots for e in f.events())
    print(f"{label} public entries={len(roots)} user callbacks={calls} native range events=0")


def forged_callbacks(path):
    rows = [line.split("\t") for line in path.read_text(encoding="utf-8").splitlines()]
    service = next(i for i, r in enumerate(rows) if r[8] == "service" and r[4] == "0600A147")
    require(rows[service + 1][-1] == "callback" and rows[service + 2][-1] == "callback-return",
            "no MethodDef callback")
    for index, field, value in [(0, 5, rows[service + 1][5]), (0, 6, "060015A4"), (1, 3, "IL_0010"),
                                (1, 4, "060015A4"), (1, 5, CORE), (1, 6, "06000000"),
                                (1, 7, "Probe::Dispose"), (2, 6, "06000008"), (2, 4, "060015A4")]:
        forged = list(rows)
        bad = list(rows[service + index])
        require(bad[field] != value, "ineffective event mutation")
        bad[field] = value
        forged[service + index] = bad
        try:
            list(parse_events(forged))
        except ValueError:
            continue
        raise ValueError("forged callback accepted")
    print("PASS rejected nine forged service and callback records")


def verify(hosts, runtime, out, baseline=None, ablated=None):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in images]
    require(all(digest(path) == images[path.name] for path in fx), "framework drift")
    caller, oracle = reference(out, "ListRanges", source(), NAMES)
    normal = tuple(n for n in NAMES if n not in ORIGINS)
    failures = tuple(ORIGINS)
    if baseline:
        original, trace, _ = capture(baseline, fx, out, caller, "old", NAMES, oracle)
        require(len(native(trace)) == len(FAST) * len(INPUTS) and
                all(original[n, x][1] == 3 for n in CURSORS for x in INPUTS) and
                all(original["Null", x] == (-3, 0) for x in INPUTS), "unexpected historical behavior")
    for label, order in (("forward", fx), ("reverse", fx[::-1])):
        check(hosts, order, out, caller, label, normal, oracle)
        check(hosts, order, out, caller, label + "-faults", failures, oracle)
    forged_callbacks(out / "forward.managed.tsv")
    for missing in ("System.Runtime.dll", "System.Collections.dll", "System.Private.CoreLib.dll"):
        reduced = [path for path in fx if path.name != missing]
        # Keep the missing-facade contract on caller sites independent of
        # Count / Capacity readers. A local iterator has no native fallback.
        selected = ("SelfSpare", "NoThrow", "InsertMemory")
        values, trace, frames = capture(hosts, reduced, out, caller, "without-" + missing, selected, oracle)
        require(not any(f.row[7] in TARGETS for f in frames) and len(native(trace)) == len(INPUTS) and
                all(values["SelfSpare", x] == (v, 0) for x, v in zip(INPUTS, oracle["SelfSpare"], strict=True)) and
                all(values[n, x][1] == 3 for n in selected[1:] for x in INPUTS),
                "wrong missing-image behavior " + missing)
        if baseline:
            before, old_trace, _ = capture(baseline, reduced, out, caller, "old-" + missing, selected, oracle)
            require(before == values and native(old_trace) == native(trace), "missing facade contract changed")
        if ablated:
            absent, t, f = capture(ablated, reduced, out, caller, "absent-" + missing, selected, oracle)
            require(not t and not f and all(v[1] == 5 for v in absent.values()), "missing registration executed")
    original = caller.read_bytes()
    for group, prefix, selected in (("bad-append", "20 01 01 15 12", ("Array", "AppendCollect")),
                                    ("bad-range", "20 02 01 08 15 12", ("InsertCollect", "BadIndex"))):
        pattern = bytes.fromhex(prefix)
        require(original.count(pattern) == 1, "ambiguous List signature")
        folder = out / group
        folder.mkdir()
        bad = folder / caller.name
        bad.write_bytes(original.replace(pattern, pattern[:-1] + b"\x11"))
        values, trace, frames = capture(hosts, fx, out, bad, group, selected, oracle)
        require(not trace and not frames and all(v[1] == 5 for v in values.values()), "bad range source accepted")
    if ablated:
        for suffix, selection in (("", normal), ("-faults", failures)):
            check(ablated, fx, out, caller, "ablated" + suffix, selection, oracle)
            for ext in (".dispatch.tsv", ".managed.tsv", ".priority_plain.log", ".bcl_audit_host.log"):
                require((out / ("forward" + suffix + ext)).read_bytes() ==
                        (out / ("ablated" + suffix + ext)).read_bytes(), "native removal changed " + ext)
    print("PASS both hosts, original AddRange and InsertRange, two orders, three omitted dependencies")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out", "baseline", "ablated"):
        parser.add_argument("--" + arg, type=Path, required=arg in ("hosts", "runtime", "out"))
    verify(**{k: path.resolve() if path else None for k, path in vars(parser.parse_args()).items()})
