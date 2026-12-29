"""Exact CoreLib closures, checked slicing and element aliases on Win64.

From the checkout root with .NET 10.0.14, SDK 10.0.403 and Python 3.11+
python -B tests/compat/bcl_audit/wide_span_cases.py --hosts NEW --runtime FX --out DIR [--before Y36]
NEW and Y36 contain priority_plain and bcl_audit_host built from the same sources.
Only the test process supplies the reference answers, MethodDefs and caller IL.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess

from char_byte_tables import ITEM, helper_events
from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from migration import require
from scalar_cases import framework
from span_slice_cases import RO, RW, TARGETS, slice_events
from span_writable_cases import WRITABLE, writable_events


TARGET = {
    ITEM: (RO, "get_Item"), WRITABLE: (RW, "get_Item"),
    "06001CDA": (RO, "get_Length"), "06001CDB": (RO, "get_IsEmpty"),
    "06001E7A": (RW, "get_Length"), "06001E7B": (RW, "get_IsEmpty"),
    **{token: (owner, "Slice") for token, (owner, _) in TARGETS.items()},
}
NUMERIC = {
    "Boolean": ("(x & 2) != 0", "(v ? x ^ 37 : x ^ 79)"),
    "SByte": ("(sbyte)(x ^ 0x9a)", "(int)v"),
    "Int16": ("(short)(x ^ 0xb315)", "(int)v"),
    "UInt16": ("(ushort)(x ^ 0xa313)", "(int)v"),
    "UInt32": ("(uint)x ^ 0x89abcdefu", "(int)(v ^ 0x89abcdefu)"),
    "Int64": ("((long)x << 29) + 71", "(int)((v - 71) >> 29)"),
    "UInt64": ("((ulong)(uint)x << 27) + 91", "(int)((v - 91) >> 27)"),
    "Double": ("(double)x + 0.75", "(int)(v - 0.75)"),
}


def numeric_cases():
    rows = {}
    for element, (value, project) in NUMERIC.items():
        cases = {
            "Array": """
        T[] a = new T[7];
        Span<T> s = a;
        Span<T> b = s.Slice(1, 5).Slice(2);
        ref T cell = ref b[x & 1];
        GC.Collect();
        cell = VALUE;
        T v = a[3 + (x & 1)];
        return PROJECT ^ s.Length ^ b.Length;""",
            "Read": """
        T[] a = new T[7];
        ReadOnlySpan<T> s = a;
        var b = s.Slice(1).Slice(2, 3);
        ref readonly T cell = ref b[x & 1];
        a[3 + (x & 1)] = VALUE;
        GC.Collect();
        T v = cell;
        return PROJECT ^ b.Length;""",
            "Stack": """
        Span<T> s = stackalloc T[6];
        Span<T> b = s.Slice(2, 4).Slice(1);
        b[x & 1] = VALUE;
        T v = s[3 + (x & 1)];
        return PROJECT ^ s.Length;""",
            "AsReadOnly": """
        Span<T> s = stackalloc T[6];
        ReadOnlySpan<T> b = s.Slice(2, 4);
        s[3 + (x & 1)] = VALUE;
        T v = b.Slice(1)[x & 1];
        return PROJECT ^ b.Length;""",
            "Ctor": """
        T[] a = new T[7];
        Span<T> s = new Span<T>(a, 1, 5);
        ReadOnlySpan<T> b = new ReadOnlySpan<T>(a, 2, 4);
        s.Slice(1)[x & 1] = VALUE;
        T v = b[x & 1];
        return PROJECT ^ s.Length ^ b.Length;""",
            "Default": """
        Span<T> s = default;
        ReadOnlySpan<T> b = s.Slice(0, 0);
        return s.Length ^ b.Length ^ (s.IsEmpty ? x : 3) ^ (b.IsEmpty ? 7 : 9);""",
            "Empty": """
        ReadOnlySpan<T> s = new T[3];
        var b = s.Slice(3);
        try { T v = b[x]; return PROJECT; }
        catch (IndexOutOfRangeException) { return x ^ 101; }""",
            "Bounds": """
        Span<T> s = new T[5];
        try { s.Slice(1, 2)[x] = VALUE; return x; }
        catch (IndexOutOfRangeException) { return x ^ 31; }""",
            "SliceBounds": """
        ReadOnlySpan<T> s = new T[5];
        try { _ = s.Slice(4, x); return x; }
        catch (ArgumentOutOfRangeException) { return x ^ 97; }""",
        }
        for variant, body in cases.items():
            body = body.replace("<T>", "<" + element + ">").replace("T[", element + "[")
            body = body.replace(" T ", " " + element + " ").replace("VALUE", value).replace("PROJECT", project)
            rows[element + variant] = (element, body)
    return rows


CASES = numeric_cases()
CASES.update({
    "ReadOnlyStore": ("Int64", """
        ReadOnlySpan<long> s = new long[4];
        return (int)s[x & 1] ^ 37;"""),
    "ReadUIntStore": ("UInt32", """
        ReadOnlySpan<uint> s = new uint[4];
        return (int)s[x & 1] ^ 37;"""),
    "UInt64High": ("UInt64", """
        var a = new ulong[6];
        Span<ulong> s = a;
        ulong bits = 0x8000000010000000UL ^ (uint)x;
        s.Slice(2, 3)[x & 1] = bits;
        ReadOnlySpan<ulong> b = a;
        return b[2 + (x & 1)] == bits ? x : ~x;"""),
    "DoubleBits": ("Double", """
        var a = new double[6];
        Span<double> s = a;
        long bits = 0x7ff8000010000000L ^ (uint)x;
        s.Slice(1, 4)[x & 1] = BitConverter.Int64BitsToDouble(bits);
        ReadOnlySpan<double> b = a;
        long copy = BitConverter.DoubleToInt64Bits(b[1 + (x & 1)]);
        return copy == bits ? x : ~x;"""),
    "DecimalWords": ("Decimal", """
        var a = new decimal[5];
        Span<decimal> s = a;
        var v = new decimal(x, 312, 4493, true, 17);
        s.Slice(1, 2)[1] = v;
        ReadOnlySpan<decimal> b = s;
        return b[2] == v ? x : ~x;"""),
    "DecimalWrite": ("Decimal", """
        decimal[] a = new decimal[7];
        Span<decimal> s = a;
        var part = s.Slice(1).Slice(2, 3);
        GC.Collect();
        part[x & 1] = x;
        return (int)a[3 + (x & 1)] ^ s.Length ^ part.Length;"""),
    "DecimalRead": ("Decimal", """
        decimal[] a = new decimal[7];
        ReadOnlySpan<decimal> s = a;
        var b = s.Slice(1, 4).Slice(2);
        a[3 + (x & 1)] = x;
        decimal v = b[x & 1];
        a[3 + (x & 1)] = ~x;
        return (int)v ^ b.Length ^ (b.IsEmpty ? 9 : 73);"""),
    "DecimalView": ("Decimal", """
        Span<decimal> s = new decimal[5];
        ReadOnlySpan<decimal> b = s.Slice(1, 3);
        s[2] = x;
        decimal v = b[1];
        s[2] = default;
        return (int)v ^ (int)b[1] ^ (s.IsEmpty ? 41 : 7);"""),
    "RangeWrite": ("Range", """
        Range[] a = new Range[5];
        Span<Range> s = a;
        var b = s.Slice(1).Slice(1, 2);
        b[x & 1] = new Range(new Index(19), new Index(29));
        Range copy = a[2 + (x & 1)];
        return copy.Start.Value ^ copy.End.Value ^ x ^ b.Length;"""),
    "RangeRead": ("Range", """
        Range[] a = new Range[6];
        ReadOnlySpan<Range> b = a;
        var s = b.Slice(1, 4).Slice(1);
        a[3] = new Range(new Index(11), new Index(73));
        Range copy = s[1];
        return copy.End.Value ^ s.Length ^ x ^ (b.IsEmpty ? 3 : 13);"""),
    "RangeView": ("Range", """
        Span<Range> s = new Range[6];
        ReadOnlySpan<Range> b = s.Slice(1);
        s[3] = new Range(new Index(7), new Index(43));
        return s[3].End.Value ^ b[2].Start.Value ^ x ^ (s.IsEmpty ? 3 : 91);"""),
    "DurationWrite": ("TimeSpan", """
        TimeSpan[] a = new TimeSpan[5];
        Span<TimeSpan> s = a;
        var b = s.Slice(1).Slice(1, 2);
        b[0] = new TimeSpan(x);
        return (int)a[2].Ticks ^ s.Length ^ (b.IsEmpty ? 7 : 17);"""),
    "DurationRead": ("TimeSpan", """
        TimeSpan[] a = new TimeSpan[6];
        Span<TimeSpan> s = a;
        var b = s.Slice(1, 4);
        a[2] = new TimeSpan(x);
        TimeSpan v = b[1];
        b[1] = default;
        return (int)v.Ticks ^ (int)s[2].Ticks ^ s.Length;"""),
    "DurationCast": ("TimeSpan", """
        TimeSpan[] a = new TimeSpan[7];
        Span<TimeSpan> s = a;
        ReadOnlySpan<TimeSpan> b = s.Slice(1, 5);
        s[3] = new TimeSpan(x);
        var c = b.Slice(1).Slice(1, 2);
        TimeSpan v = c[0];
        return (int)v.Ticks ^ b.Length ^ (c.IsEmpty ? 89 : 7);"""),
    "DurationCtor": ("TimeSpan", """
        TimeSpan[] a = new TimeSpan[7];
        ReadOnlySpan<TimeSpan> s = new ReadOnlySpan<TimeSpan>(a, 2, 4);
        a[4] = new TimeSpan(x);
        return (int)s.Slice(1)[1].Ticks ^ s.Length;"""),
    "DurationMixed": ("TimeSpan", """
        GC.Collect();
        ReadOnlySpan<TimeSpan> pauses = GC.GetGCMemoryInfo().PauseDurations;
        TimeSpan[] a = new TimeSpan[4];
        ReadOnlySpan<TimeSpan> s = a;
        var b = s.Slice(1, 2);
        var tail = pauses.Slice(1, 1);
        a[2] = new TimeSpan(x);
        GC.Collect();
        long ticks = tail[0].Ticks;
        int match = ticks == pauses[1].Ticks ? 73 : 29;
        return (int)b[1].Ticks ^ match ^ tail.Length;"""),
    "DurationEmpty": ("TimeSpan", """
        GC.Collect();
        ReadOnlySpan<TimeSpan> pauses = GC.GetGCMemoryInfo().PauseDurations;
        var end = pauses.Slice(pauses.Length, 0);
        try { return (int)end[x].Ticks; }
        catch (IndexOutOfRangeException) { return x ^ 17; }"""),
    "GenerationRead": ("GCGenerationInfo", """
        GC.Collect();
        var source = GC.GetGCMemoryInfo().GenerationInfo;
        var b = source.Slice(1, 3).Slice(1);
        GC.Collect();
        long size = b[0].SizeAfterBytes;
        int match = size == source[2].SizeAfterBytes ? 61 : 47;
        return x ^ match ^ b.Length ^ (b.IsEmpty ? 15 : 13);"""),
    "GenerationBounds": ("GCGenerationInfo", """
        GC.Collect();
        var source = GC.GetGCMemoryInfo().GenerationInfo;
        try { _ = source.Slice(source.Length - 1, x); return x; }
        catch (ArgumentOutOfRangeException) { return x ^ 43; }"""),
})


def source():
    methods, calls = [], []
    for name, (element, body) in CASES.items():
        methods.append(f"    public static int {name}(int x)\n    {{{body}\n    }}")
        calls.append(f"        Row(nameof({name}), {name}, typeof({element}));")
    oracle = r"""
    private static void Row(string name, Converter<int, int> invoke, Type element)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine(name + "\t" + string.Join("\t", Array.ConvertAll(inputs, invoke)));
        var method = invoke.Method;
        byte[] il = method.GetMethodBody().GetILAsByteArray();
        var codes = new Dictionary<int, OpCode>();
        foreach (var field in typeof(OpCodes).GetFields(BindingFlags.Public | BindingFlags.Static))
            if (field.GetValue(null) is OpCode op) codes[(ushort)op.Value] = op;
        for (int i = 0; i < il.Length;)
        {
            int p = i;
            int code = il[i++];
            var op = codes[code == 0xfe ? 0xfe00 | il[i++] : code];
            if (op == OpCodes.Call)
            {
                int token = BitConverter.ToInt32(il, i);
                var target = method.Module.ResolveMethod(token);
                var owner = target.DeclaringType;
                if (owner.IsGenericType && owner.GetGenericTypeDefinition() is Type def &&
                    (def == typeof(Span<>) || def == typeof(ReadOnlySpan<>)) &&
                    target.Name is "Slice" or "get_Item" or "get_Length" or "get_IsEmpty")
                {
                    if (owner.GetGenericArguments()[0] != element || target.IsStatic) throw new Exception(name);
                    Console.Error.WriteLine($"{name}\t{method.MetadataToken:X8}\tIL_{p:X4}\t{token:X8}" +
                                            $"\t{target.MetadataToken:X8}\t{def.FullName}\t{target.Name}" +
                                            $"\t{Convert.ToHexString(il)}");
                }
            }
            i += op.OperandType switch
            {
                OperandType.InlineNone => 0,
                OperandType.ShortInlineBrTarget or OperandType.ShortInlineI or OperandType.ShortInlineVar => 1,
                OperandType.InlineVar => 2,
                OperandType.InlineI8 or OperandType.InlineR => 8,
                OperandType.InlineSwitch => 4 + 4 * BitConverter.ToInt32(il, i),
                _ => 4
            };
        }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception();
"""
    return "\n".join(["using System;", "using System.Reflection;", "using System.Reflection.Emit;",
                      "using System.Collections.Generic;", "public static class Entry", "{", *methods, oracle,
                      *calls, "    }", "}"])


def prepare(out):
    dll = build(out / "caller", "WideSpanCases", source(), "<OutputType>Exe</OutputType>" + PROJECT)
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", dll],
                            capture_output=True, timeout=180)
    (out / "reference.tsv").write_bytes(oracle.stdout)
    (out / "sites.tsv").write_bytes(oracle.stderr)
    oracle.check_returncode()
    rows, sites = {}, defaultdict(list)
    for line in oracle.stdout.decode("ascii").splitlines():
        name, *values = line.split("\t")
        require(name not in rows and len(values) == len(INPUTS), "oracle answer count")
        rows[name] = list(map(int, values))
    for line in oracle.stderr.decode("ascii").splitlines():
        name, method, il, raw, token, owner, member, body = line.split("\t")
        pos = int(il[3:], 16)
        code = bytes.fromhex(body)
        require(method.startswith("06") and raw.startswith("0A") and TARGET[token] == (owner, member),
                "closed call metadata")
        require(code[pos:pos + 5] == b"\x28" + int(raw, 16).to_bytes(4, "little"), "span call operand")
        sites[name].append((method, il, raw, token, code))
    require(list(rows) == list(sites) == list(CASES), "missing caller")
    for element in (*NUMERIC, "Decimal", "Range", "TimeSpan", "GCGenerationInfo"):
        actual = {site[3] for name, calls in sites.items() if CASES[name][0] == element for site in calls}
        wanted = {token for token, (owner, _) in TARGET.items() if element != "GCGenerationInfo" or owner == RO}
        require(actual == wanted, f"{element} missing target")
    return dll, rows, sites


def expected_events(entry, client, site, fault):
    method, il, raw, token, _ = site
    if token in TARGETS:
        return slice_events(entry, client, method, il, raw, token, fault)
    if token == WRITABLE:
        return writable_events(entry, client, method, il, raw, fault)
    owner, name = TARGET[token]
    frame = [entry, client, method, il, raw, CORE, token, owner + "::" + name]
    children = helper_events(entry, fault) if token == ITEM else []
    return [frame + ["enter"], *children, frame + ["unwind" if fault else "return"]]


def check(hosts, out, label, images, dll, rows, sites, rejected=None):
    actual, dispatch, trace = invoke(hosts, out, label, images, dll, rows)
    client = digest(dll)
    expected = []
    denied = set()
    for name, values in rows.items():
        entry = "Entry::" + name
        lines = [line for line in dispatch if line[4] == entry]
        if name == rejected or label in ("before", "no-core", "no-facade", "absent"):
            status = 3 if name == rejected else 5
            wanted = [(sentinel, status) for sentinel, _ in answers(name, values, "reject")]
            require([actual[name, x] for x in INPUTS] == wanted and not lines, f"{label}/{name} refusal")
            denied.add(entry)
            continue
        require([actual[name, x] for x in INPUTS] == [(v, 0) for v in values], f"{label}/{name} data")
        offsets = {site[1] for site in sites[name]}
        runs = [row for row in lines if row[1] in offsets]
        require(len(runs) == 2 * len(INPUTS) * len(offsets), f"{label}/{name} dispatch count")
        for i in range(len(runs) // 2):
            index, position = divmod(i, len(offsets))
            site = sites[name][position]
            method, il, raw, token, _ = site
            call, result = runs[2 * i:2 * i + 2]
            fault = ((name.endswith("Empty") and token == ITEM) or
                     (name.endswith("Bounds") and index >= 2 and position == len(offsets) - 1))
            target = "::".join(TARGET[token])
            require(call == [entry, il, "28", raw, entry, method], f"{name} caller")
            require(result == [target, il, "20001" if fault else "20000", token, entry, method],
                    f"{name} managed target")
            expected.extend(expected_events(entry, client, site, fault))
    observed, active = [], False
    for line in trace.read_text().splitlines():
        row = line.split("\t")
        require(row[0] not in denied, "rejected entry executed")
        if row[1] == client and row[6] in TARGET:
            require(active == (row[-1] != "enter"), "unbalanced span frame")
            active = not active
            observed.append(row)
        elif active:
            observed.append(row)
    require(observed == expected and not active, f"{label} wrong managed subtree")
    print("PASS", label, len(actual), "rows", len(expected), "managed subtree events", flush=True)


def run(hosts, runtime, out, before):
    out.mkdir(parents=True)
    images = framework(runtime)
    dll, rows, sites = prepare(out)
    if before:
        check(before, out, "before", images, dll, rows, sites)
    check(hosts, out, "full", images, dll, rows, sites)
    check(hosts, out, "no-core", images[:1], dll, rows, sites)
    check(hosts, out, "no-facade", images[1:], dll, rows, sites)
    check(hosts, out, "absent", [], dll, rows, sites)
    data = dll.read_bytes()
    for name, other in (("Int16Array", "UInt16Array"), ("SByteArray", "BooleanArray"),
                        ("Int64Array", "UInt64Array"), ("UInt64Array", "DoubleArray"),
                        ("DoubleArray", "Int64Array"), ("Int64Array", "Int64Read"),
                        ("DecimalWrite", "DurationWrite"), ("RangeWrite", "DecimalWrite")):
        _, il, _, _, body = next(site for site in sites[name] if site[3] == WRITABLE)
        raw = next(site[2] for site in sites[other] if site[3] in (ITEM, WRITABLE))
        operand = int(il[3:], 16) + 1
        patched = body[:operand] + int(raw, 16).to_bytes(4, "little") + body[operand + 4:]
        require(data.count(body) == 1 and patched != body, "crossed call site")
        label = "cross-" + name + "-" + other
        mutant = out / (label + ".dll")
        mutant.write_bytes(data.replace(body, patched))
        group = {name: rows[name], "DoubleStack": rows["DoubleStack"]}
        check(hosts, out, label, images, mutant, group, sites, name)
    # Keep the genuine read-only owner, modifiers and call operand. Change
    # only the consumer to an IL store of a constant through the alias.
    for name, tail, store in (
            ("ReadOnlyStore", b"\x4c\x69\x1f\x25\x61\x2a", b"\x16\x6a\x55\x16\x00\x2a"),
            ("ReadUIntStore", b"\x4b\x1f\x25\x61\x2a", b"\x16\x54\x16\x00\x2a")):
        _, il, _, _, body = sites[name][0]
        pos = int(il[3:], 16) + 5
        require(data.count(body) == 1 and body[pos:] == tail, "readonly IL shape")
        mutant = out / (name + ".dll")
        mutant.write_bytes(data.replace(body, body[:pos] + store))
        group = {name: rows[name], "DoubleStack": rows["DoubleStack"]}
        check(hosts, out, "store-" + name, images, mutant, group, sites, name)
    check(hosts, out, "restored", images[::-1], dll, rows, sites)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("hosts", "runtime", "out"):
        parser.add_argument("--" + flag, type=Path, required=True)
    parser.add_argument("--before", type=Path)
    args = parser.parse_args()
    run(args.hosts, args.runtime, args.out, args.before)
