"""Exercise the actual Windows x64 10.0.14 List<Int32> insertion methods.

Use --hosts DIR --runtime FX --out NEW. Optional --baseline DIR keeps
native List insertion registrations. --ablated DIR omits just those two
registrations, retaining the rest of the same implementation.
"""
import argparse
from collections import Counter
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from list_add import COLLECTIONS
from list_add_linked import LIST, reference, run
from migration import require


INSERT = LIST + "Insert"
RANGE = LIST + "InsertRange"
NATIVE = {"0000000D", "0000000E"}
BASIC = ("Empty", "Spare", "Single", "Append", "Grow", "ListSource", "ArraySource", "ArraySpare",
         "EmptyArray", "EmptyList", "SelfFront", "SelfMiddle", "SelfEnd", "SelfSpare", "Missing")
FAULTS = ("InsertDetails", "RangeDetails", "NullDetails", "InsertFault", "RangeFault", "NullFault")
LIMITS = ("Short", "Exact", "RangeShort", "RangeExact")
CS = r"""
using System;
using System.Collections.Generic;

public static class Entry {
    public static int Empty(int x) {
        var a = new List<int>();
        a.Insert(0, x);
        return a[0] ^ (a.Count + 7 * a.Capacity);
    }
    public static int Spare(int x) {
        var a = new List<int>(6) { x, ~x, 31, 37 };
        var e = a.GetEnumerator();
        e.MoveNext();
        a.Insert(1, x * 5);
        try { e.MoveNext(); return -1; }
        catch (InvalidOperationException) {
            return a[0] + 3 * a[1] + 7 * a[2] + 11 * a[3] + 13 * a[4] + a.Count + a.Capacity;
        }
    }
    public static int Single(int x) {
        var a = new List<int>(2) { x };
        a.Insert(0, ~x);
        return a[0] * 7 + a[1];
    }
    public static int Append(int x) {
        var a = new List<int>(2) { 3 };
        a.Insert(1, x);
        a.Insert(2, ~x);
        return a[0] + 5 * a[1] + 7 * a[2] + a.Capacity;
    }
    public static int Grow(int x) {
        var a = new List<int>(4) { 2, x, 7, 11 };
        a.Insert(2, ~x);
        return a[0] + 5 * a[1] + 7 * a[2] + 11 * a[3] + 13 * a[4] + a.Capacity;
    }
    public static int ListSource(int x) {
        var a = new List<int>(2) { 7, x };
        var b = new List<int>(6) { ~x, 3, 11 };
        var e = b.GetEnumerator();
        a.InsertRange(1, b);
        if (!e.MoveNext() || e.Current != ~x) return -2;
        return a[0] + 5 * a[1] + 7 * a[2] + 11 * a[3] + 13 * a[4] + a.Capacity + b.Count;
    }
    public static int ArraySource(int x) {
        var a = new List<int>(3) { 7, x, 11 };
        var b = new int[] { ~x, 3, 5, 9, 13 };
        a.InsertRange(1, b);
        return a[0] + 5 * a[1] + 7 * a[2] + 11 * a[3] + 13 * a[4] +
               17 * a[5] + 19 * a[6] + 23 * a[7] + a.Capacity + b[0];
    }
    public static int ArraySpare(int x) {
        var a = new List<int>(7) { 7, x, 11, 13 };
        var b = new int[] { ~x, x + 3 };
        a.InsertRange(0, b);
        return a[0] + 5 * a[1] + 7 * a[2] + 11 * a[3] + 13 * a[4] + 17 * a[5] + a.Count;
    }
    public static int EmptyArray(int x) {
        var a = new List<int>(1) { x };
        var e = a.GetEnumerator();
        a.InsertRange(1, new int[0]);
        return e.MoveNext() ? e.Current + a.Capacity : -2;
    }
    public static int EmptyList(int x) {
        var a = new List<int>();
        var e = a.GetEnumerator();
        a.InsertRange(0, a);
        return e.MoveNext() ? -2 : x + a.Capacity;
    }
    public static int SelfFront(int x) {
        var a = new List<int>(3) { x, 7, 11 };
        a.InsertRange(0, a);
        return a[0] + 5 * a[1] + 7 * a[2] + 11 * a[3] + 13 * a[4] + 17 * a[5] + a.Capacity;
    }
    public static int SelfMiddle(int x) {
        var a = new List<int>(3) { x, 7, ~x };
        var e = a.GetEnumerator();
        a.InsertRange(1, a);
        try { e.MoveNext(); return -2; }
        catch (InvalidOperationException) {
            return a[0] + 5 * a[1] + 7 * a[2] + 11 * a[3] + 13 * a[4] + 17 * a[5] + a.Capacity;
        }
    }
    public static int SelfEnd(int x) {
        var a = new List<int>(3) { 2, x, 11 };
        a.InsertRange(3, a);
        return a[0] + 5 * a[1] + 7 * a[2] + 11 * a[3] + 13 * a[4] + 17 * a[5] + a.Capacity;
    }
    public static int SelfSpare(int x) {
        var a = new List<int>(7) { 7, x, 3 };
        a.InsertRange(2, a);
        return a[0] + 5 * a[1] + 7 * a[2] + 11 * a[3] + 13 * a[4] + 17 * a[5];
    }
    public static int Missing(int x) {
        List<int> a = null;
        try { a.Insert(x, x); return -1; } catch (NullReferenceException) {}
        try { a.InsertRange(x, null); return -2; } catch (NullReferenceException) { return x; }
    }
    public static int InsertDetails(int x) {
        var a = new List<int>();
        try { a.Insert(x | 1, x); return -1; }
        catch (ArgumentOutOfRangeException e) { return e.ParamName == "index" ? e.Message.Length : -2; }
    }
    public static int RangeDetails(int x) {
        var a = new List<int>(1) { x };
        var view = a.GetEnumerator();
        try { a.InsertRange(-1, a); return -1; }
        catch (ArgumentOutOfRangeException e) {
            return e.ParamName == "index" && view.MoveNext() && view.Current == x ? e.Message.Length : -2;
        }
    }
    public static int NullDetails(int x) {
        var a = new List<int>();
        try { a.InsertRange(x, null); return -1; }
        catch (ArgumentNullException e) { return e.ParamName == "collection" ? e.Message.Length : -2; }
    }
    public static int InsertFault(int x) {
        var a = new List<int>();
        a.Insert(x | 1, x);
        return -1;
    }
    public static int RangeFault(int x) {
        var a = new List<int>();
        a.InsertRange(x | 1, a);
        return -1;
    }
    public static int NullFault(int x) {
        var a = new List<int>();
        a.InsertRange(x, null);
        return -1;
    }
    public static int Short(int x) {
        var a = new List<int>(2) { x, 5 };
        _ = new List<int>((1 << 20) - 3);
        a.Insert(1, ~x);
        return a[1];
    }
    public static int Exact(int x) {
        var a = new List<int>(2) { x, 5 };
        _ = new List<int>((1 << 20) - 4);
        a.Insert(1, ~x);
        return a[1];
    }
    public static int RangeShort(int x) {
        var a = new List<int>(2) { x, 5 };
        _ = new List<int>((1 << 20) - 3);
        a.InsertRange(1, a);
        return a[1];
    }
    public static int RangeExact(int x) {
        var a = new List<int>(2) { x, 5 };
        _ = new List<int>((1 << 20) - 4);
        a.InsertRange(1, a);
        return a[1];
    }
    public static void Main() {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int,int>[] { METHODS }) {
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, x => {
                try { return run(x); }
                catch (ArgumentOutOfRangeException e) when (e.ParamName == "index" &&
                    (run == InsertFault || run == RangeFault)) { return 0; }
                catch (ArgumentNullException e) when (e.ParamName == "collection" && run == NullFault) { return 0; }
            })));
        }
    }
}
""".replace("METHODS", ", ".join(BASIC + FAULTS + LIMITS))


# Per invocation, include both overloads and the original, physical Copy
# callsites. SelfFront and SelfEnd issue a zero-length copy which must also
# run the framework implementation.
COPY = {
    "Empty": (), "Spare": (0x4D,), "Single": (0x4D,), "Append": (0x21,), "Grow": (0x21, 0x42),
    "ListSource": (0x21, 0x42, 0x0F), "ArraySource": (0x21, 0x42, 0x0E), "ArraySpare": (0x70, 0x0E),
    "EmptyArray": (), "EmptyList": (), "SelfFront": (0x42, 0x88, 0xA7),
    "SelfMiddle": (0x21, 0x42, 0x88, 0xA7), "SelfEnd": (0x21, 0x88, 0xA7),
    "SelfSpare": (0x70, 0x88, 0xA7),
}
SITES = {
    0x21: "0600A462", 0x42: "0600A462", 0x4D: "0600A478", 0x70: "0600A47A", 0x88: "0600A47A",
    0xA7: "0600A47A", 0x0E: "06000310", 0x0F: "0600A45F",
}
GREW = {"Empty", "Append", "Grow", "ListSource", "ArraySource", "SelfFront", "SelfMiddle", "SelfEnd"}
TARGET = {INSERT: "0600A478", RANGE: "0600A47A"}


def native(trace):
    return Counter(r[3] for r in trace if r[2] == "100B8" and r[3] in NATIVE)


def public_rows(hosts, fx, out, caller, group, rows, linked):
    trace, frames = run(hosts, fx, out, caller, group, rows)
    calls = [f for f in frames if f.row[7] in TARGET]
    if not linked:
        expected = Counter({"0000000D": 30, "0000000E": 45}) if len(rows) == len(BASIC) else Counter(
            {"0000000D": 5, "0000000E": 5})
        require(not calls and native(trace) == expected, group + " unexpected native baseline")
        return
    require(not native(trace), group + " native insertion observed")
    wanted = Counter({"Entry::" + name: 10 if name == "Append" else 5 for name in COPY})
    require(Counter(f.row[0] for f in calls) == wanted, "missing signed insertion sites")
    caller_hash = digest(caller)
    for f in calls:
        name = f.row[0][7:]
        key = INSERT if name in BASIC[:5] else RANGE
        require(f.row[1] == caller_hash and f.row[4].startswith("0A") and f.outcome == "return" and
                f.row[5:8] == (CORE, TARGET[key], key), "invalid root insertion " + name)
        events = list(f.events())[1:-1]
        require(all(e.row[1] == CORE and e.row[5] == CORE for e in events), "wrong implementation image")
        entered = [e for e in events if e.event == "enter"]
        tokens = Counter(e.row[6] for e in entered)
        copies = [e for e in entered if e.row[7] == "System.Array::Copy"]
        expected = COPY[name]
        if name == "Append" and f.row[3] == "IL_0011":
            expected = ()
        actual = [(e.row[2], e.row[3], e.row[4], e.row[6]) for e in copies]
        desired = [(SITES[il], f"IL_{il:04X}", *(["0600027E" if il == 0x21 else "0600027F"] * 2))
                   for il in expected]
        require(actual == desired, f"{name} wrong array copy sites {actual}")
        grows = name in GREW and (name != "Append" or bool(expected))
        require(tokens["0600A462"] == tokens["0600A463"] == int(grows), "wrong capacity path " + name)
        for token in ("06001EAB", "06008147", "06008149", "06008143"):
            require(tokens[token] == len(expected), "missing managed array method " + token)
        require(tokens["06000269"] == 2 * len(expected), "wrong array length count")
        if key == RANGE:
            array = name.startswith("Array") or name == "EmptyArray"
            require(tokens["06000311" if array else "0600A445"] == 1, "collection count")
            require(tokens["06000310"] == int(name in ("ArraySource", "ArraySpare")) and
                    tokens["0600A45F"] == int(name == "ListSource"), "wrong collection dispatch")
        overlap = name in ("Spare", "ArraySpare")
        require(tokens["06000369"] == int(overlap), "wrong pinning route")
        services = [e for e in events if e.event == "service"]
        require(all(e.row[7].startswith(("System.Runtime.CompilerServices.Unsafe::",
                                        "System.Runtime.CompilerServices.RuntimeHelpers::")) or
                    e.row[6] == "0600035F" for e in services), "native ordinary method")
        imports = [e for e in services if e.row[6] == "0600035F"]
        require(len(imports) == int(overlap) and all(e.row[2:5] ==
                ("06000369", "IL_000B", "0600035F") for e in imports), "wrong buffer QCall")


def faults(hosts, fx, out, caller, oracle):
    values, trace, frames = capture(hosts, fx, out, caller, "faults", FAULTS, oracle)
    require(not native(trace), "exception handled by native insertion")
    for name in FAULTS:
        for x, expected in zip(INPUTS, oracle[name], strict=True):
            if name.endswith("Fault"):
                require(values[name, x] == (-2147483648, 6) and expected == 0, "uncaught insertion exception")
            else:
                require(values[name, x] == (expected, 0) and expected > 0, "wrong exception details")
    log = (out / "faults.priority_plain.log").read_text(encoding="utf-8")
    paths = {"Insert": ("06002476", "IL_0007"), "Range": ("06002453", "IL_0008"),
             "Null": ("06002473", "IL_000B")}
    for token, il in paths.values():
        require(log.count(f"origin=0x{token} {il}") == len(INPUTS), "wrong physical exception origin")
    calls = [f for f in frames if f.row[7] in TARGET]
    require(len(calls) == len(INPUTS) * len(FAULTS), "exception dispatch count")
    for f in calls:
        key = next(k for k in paths if f.row[0].startswith("Entry::" + k))
        token, il = paths[key]
        require(f.outcome == "unwind" and f.row[6] == TARGET[INSERT if key == "Insert" else RANGE],
                "wrong insertion unwind")
        thrown = [e for e in f.events() if e.event == "throw"]
        require(len(thrown) == 1 and thrown[0].row[2:4] == (token, il), "wrong managed throw")


def limits(hosts, fx, out, caller, oracle):
    values, trace, _ = capture(hosts, fx, out, caller, "limits", LIMITS, oracle)
    require(not native(trace), "native quota handling")
    for name in LIMITS:
        for x, expected in zip(INPUTS, oracle[name], strict=True):
            if name.endswith("Short"):
                require(values[name, x][1] == 7, "excess insertion accepted")
            else:
                require(values[name, x] == (expected, 0), "exact insertion quota not accepted")
    log = (out / "limits.priority_plain.log").read_text(encoding="utf-8")
    require(log.count("origin=0x0600A462 IL_0010") == 2 * len(INPUTS), "wrong allocation site")


def negatives(hosts, fx, out, caller, oracle):
    original = caller.read_bytes()
    for group, pattern, names in (("bad-index", "06 20 02 01 08 13 00", ("Empty", "InsertDetails", "InsertFault")),
                                  ("bad-range", "20 02 01 08 15 12", ("ArraySource", "SelfMiddle", "RangeFault"))):
        signature = bytes.fromhex(pattern)
        require(original.count(signature) == 1, "ambiguous index signature")
        folder = out / group
        folder.mkdir()
        bad = folder / caller.name
        bad.write_bytes(original.replace(signature, signature.replace(b"\x08", b"\x09")))
        values, trace, frames = capture(hosts, fx, out, bad, group, names, oracle)
        require(not trace and not frames and all(code == 5 for _, code in values.values()), "unsigned index bound")


def verify(hosts, runtime, out, baseline, ablated):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in images]
    require(all(digest(p) == images[p.name] for p in fx), "unexpected framework")
    caller, oracle = reference(out, "ListInsertion", CS, BASIC + FAULTS + LIMITS)
    rows = {name: oracle[name] for name in BASIC}
    if baseline:
        public_rows(baseline, fx, out, caller, "baseline", rows, False)
    for missing in ("System.Runtime.dll", "System.Collections.dll"):
        public_rows(hosts, [p for p in fx if p.name != missing], out, caller, "without-" + missing, rows, False)
    # get_Count and get_Capacity have separate facade requirements. Isolate
    # only the insertion callsite and element reads for the CoreLib omission.
    reduced = [path for path in fx if path.name != "System.Private.CoreLib.dll"]
    subset = {name: rows[name] for name in ("Single", "SelfSpare", "Missing")}
    public_rows(hosts, reduced, out, caller, "without-CoreLib", subset, False)
    if baseline:
        old, old_calls, _ = capture(baseline, reduced, out, caller, "before-CoreLib", BASIC, rows)
        new, new_calls, _ = capture(hosts, reduced, out, caller, "after-CoreLib", BASIC, rows)
        require(new == old and native(old_calls) == native(new_calls), "CoreLib omission contract changed")
    for group, images in (("forward", fx), ("reverse", fx[::-1])):
        public_rows(hosts, images, out, caller, group, rows, True)
    faults(hosts, fx, out, caller, oracle)
    limits(hosts, fx, out, caller, oracle)
    negatives(hosts, fx, out, caller, oracle)
    if ablated:
        public_rows(ablated, fx, out, caller, "ablated", rows, True)
        for suffix in (".dispatch.tsv", ".managed.tsv", ".priority_plain.log", ".bcl_audit_host.log"):
            require((out / ("forward" + suffix)).read_bytes() == (out / ("ablated" + suffix)).read_bytes(),
                    "removing insertion registrations changed " + suffix)
        values, trace, frames = capture(ablated, reduced, out, caller, "absent", BASIC, rows)
        require(not trace and not frames and all(status == 5 for _, status in values.values()),
                "missing insertions reached execution")
    print("PASS both hosts, 75 managed insertion returns per order, three native omissions")
    print("PASS 15 caught and 15 uncaught exceptions, 20 quota rows and 30 invalid signatures")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--ablated", type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.baseline, args.ablated)
