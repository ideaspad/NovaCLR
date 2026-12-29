"""TASK-028 Decimal receiver selection across initialized frame slots and external borrows.

python -B tests/compat/bcl_audit/decimal_local.py --hosts HOSTS --runtime FX --out NEW
Windows x64 .NET 10.0.14, SDK 10.0.403 and both audit hosts. Mismatches fail the process.
"""
import argparse
import json
from pathlib import Path

import decimal_field as fields
from decimal_cases import IMAGES, INPUTS, invoke
from migration import require


SOURCE = r"""
using System;

public sealed class Holder
{
    public decimal Amount;
}

public static class Entry
{
    public static int Compare(int x)
    {
        decimal first = new decimal(x);
        decimal second = 1.00m;
        int cmp = (x < 0 ? ref first : ref second).CompareTo(first);
        return cmp + ((x < 0 ? ref second : ref first).Equals(second) ? 10 : 0);
    }

    static decimal Replace(decimal[] array, int x)
    {
        array[1] = new decimal(x);
        GC.Collect();
        return array[1];
    }

    public static int Copy(int x)
    {
        var a = new decimal[] { 9m, 1.00m };
        decimal copy = a[1];
        return (x < 0 ? ref copy : ref a[1]).CompareTo(Replace(a, x));
    }

    public static int Reverse(int x)
    {
        var a = new decimal[] { 9m, 1.00m };
        decimal copy = a[1];
        return (x < 0 ? ref a[1] : ref copy).Equals(Replace(a, x)) ? 1 : 0;
    }

    static decimal Collect(int x)
    {
        GC.Collect();
        return new decimal(x);
    }

    public static int Field(int x)
    {
        decimal copy = new decimal(x);
        return (x < 0 ? ref copy : ref new Holder { Amount = 1.00m }.Amount).CompareTo(Collect(x));
    }

    public static int Nested(int x)
    {
        decimal first = new decimal(x);
        decimal second = 1.00m;
        var a = new decimal[] { 9m, 0m };
        return (x < 0 ? ref a[1] : ref (x == 0 ? ref second : ref first)).CompareTo(Collect(x));
    }

    public static int Bounds(int x)
    {
        var a = new decimal[1];
        decimal copy = new decimal(x);
        try { return (a.Length == 0 ? ref copy : ref a[1]).CompareTo(Collect(x)); }
        catch (IndexOutOfRangeException) { return 17; }
    }

    static decimal Blocked;
    public static int StaticField(int x)
    {
        decimal local = new decimal(x);
        return (x < 0 ? ref local : ref Blocked).CompareTo(local);
    }

    static int[] Inputs => [0,1,-1,int.MinValue,int.MaxValue];

    static void Row(Converter<int,int> test, int expected)
    {
        var m = test.Method;
        Console.WriteLine("Entry\t" + m.Name + "\t" + string.Join("\t", Array.ConvertAll(Inputs, test)));
        var il = m.GetMethodBody().GetILAsByteArray();
        int amount = typeof(Holder).GetField("Amount").MetadataToken;
        int sources = 0;
        for (int i = 0; i + 4 < il.Length; ++i)
        {
            int token = BitConverter.ToInt32(il, i+1);
            if (il[i] == 0x12 && il[i+1] < m.GetMethodBody().LocalVariables.Count &&
                m.GetMethodBody().LocalVariables[il[i+1]].LocalType == typeof(decimal)) sources |= 1;
            if (il[i] == 0x7C && token == amount) sources |= 2;
            if (il[i] == 0x8F && il[i+4] == 1 && m.Module.ResolveType(token) == typeof(decimal)) sources |= 4;
            if (il[i] != 0x28 || il[i+4] != 0x0A) continue;
            var target = m.Module.ResolveMethod(token);
            if (target.DeclaringType != typeof(decimal) || target.IsStatic ||
                (target.Name != "CompareTo" && target.Name != "Equals")) continue;
            if (sources != expected || target.GetParameters().Length != 1 ||
                target.GetParameters()[0].ParameterType != typeof(decimal)) throw new Exception(m.Name);
            sources = 0;
            Console.Error.WriteLine($"{m.Name}\t{m.MetadataToken:X8}\tIL_{i:X4}\t{token:X8}\t" +
                                    $"{target.MetadataToken:X8}\t{target.Name}");
        }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(decimal).Assembly.Location);
        Console.WriteLine("Entry\tStaticField\t" + string.Join("\t", Array.ConvertAll(Inputs, StaticField)));
        Row(Compare, 1);
        Row(Copy, 5);
        Row(Reverse, 5);
        Row(Field, 3);
        Row(Nested, 5);
        Row(Bounds, 5);
    }
}
"""


def operands(name, x):
    n = f"{x}m"
    return {
        "Compare": [("CompareTo", n if x < 0 else "1.00m", n),
                    ("Equals", "1.00m" if x < 0 else n, "1.00m")],
        "Copy": [("CompareTo", "1.00m" if x < 0 else n, n)],
        "Reverse": [("Equals", n if x < 0 else "1.00m", n)],
        "Field": [("CompareTo", n if x < 0 else "1.00m", n)],
        "Nested": [("CompareTo", "0m" if x < 0 else "1.00m" if x == 0 else n, n)],
        "Bounds": [("CompareTo", "0m", n)],
    }[name]


def reject_changes(args):
    """Keep the receiver selection, remove its initialization or try a writable call."""
    out = args.out.resolve()
    entries = {m["name"]: bytes.fromhex(m["il"])
               for m in map(json.loads, (out / "metadata.jsonl").read_text(encoding="utf-8").splitlines())
               if m["kind"] == "entry"}
    caller = (out / "caller/bin/Release/net10.0/DecimalLocal.dll").read_bytes()
    body = entries["Entry::Copy"]
    code = caller.index(body)
    require(code >= 12 and caller.count(body) == 1 and caller[code-12:code-10] == b"\x13\x30" and
            int.from_bytes(caller[code-8:code-4], "little") == len(body), "unexpected Copy header")
    # SDK 10.0.403 emits stloc.1 immediately before the conditional branch.
    # Check the whole suffix before changing either isolated copy.
    store = len(body) - 29
    join = len(body) - 13
    require(body[store:store+8] == bytes.fromhex("0B 02 16 32 09 06 17 8F") and
            body[join-4:join+3] == bytes.fromhex("2B 02 12 01 06 02 28") and
            body[join+7] == 0x28 and body[-1] == 0x2A, "unexpected Copy selection")
    unassigned = bytearray(caller)
    unassigned[code-12] &= ~0x10  # clear InitLocals
    unassigned[code+store] = 0x26  # pop instead of stloc.1

    # Replace the argument helper and comparison with ldarg.0, call .ctor(int).
    # The initialized array element or local still must not confer write access.
    ctor = entries["Entry::Compare"][3:8]
    require(ctor[0] == 0x28 and ctor[4] == 0x0A and b"\x73" + ctor[1:] in body, "constructor token")
    writable = bytearray(caller)
    writable[code+join:code+len(body)] = b"\x02" + ctor + bytes(5) + b"\x16\x2a"
    images = [args.runtime.resolve() / name for name in IMAGES]
    for label, sample, status, offset in (("unassigned", unassigned, 5, join), ("write", writable, 3, join+1)):
        path = out / (label + ".dll")
        path.write_bytes(sample)
        actual, trace, managed = invoke(args.hosts.resolve(), out, label, images, path, {"Copy": [0] * len(INPUTS)})
        log = (out / (label + ".priority_plain.log")).read_text(encoding="utf-8")
        require(all(actual["Copy", x] == (-2147483648, status) for x in INPUTS) and
                log.count(f"IL_{offset:04X}:") == len(INPUTS) and not trace and not managed.read_bytes(),
                "expected pre-execution rejection " + label)
        print("PASS", label, len(INPUTS), "rows per host", "status", status, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--before", type=Path, help="optional frozenO host directory")
    args = parser.parse_args()
    fields.verify(args, assembly="DecimalLocal", source=SOURCE, values=operands,
                  faults=("Bounds",), count=6, label_name="local", script=__file__)
    reject_changes(args)
