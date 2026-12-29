"""TASK-028 selected Decimal copies returned across ordinary frames, Windows .NET 10.0.14.

python -B tests/compat/bcl_audit/decimal_return.py --hosts HOSTS --runtime FX --out NEW
The plain and audit hosts must agree. A result or managed path mismatch fails the run.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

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
    static decimal LocalCopy(int x)
    {
        decimal first = new decimal(x);
        decimal second = 1.00m;
        ref readonly decimal source = ref (x < 0 ? ref first : ref second);
        return source;
    }

    static decimal ArrayCopy(decimal[] a, int x)
    {
        decimal local = 1.00m;
        ref readonly decimal source = ref (x < 0 ? ref local : ref a[1]);
        return source;
    }

    static decimal FieldCopy(Holder h, int x)
    {
        decimal local = 1.00m;
        ref readonly decimal source = ref (x < 0 ? ref h.Amount : ref local);
        return source;
    }

    static decimal ParameterCopy(decimal a, decimal b, int x)
    {
        ref readonly decimal source = ref (x == 0 ? ref b : ref a);
        return source;
    }

    static decimal Forward(decimal[] a, int x)
    {
        decimal result = ArrayCopy(a, x);
        a[1] = 9m;
        GC.Collect();
        return result;
    }

    public static int Compare(int x)
    {
        decimal copy = LocalCopy(x);
        int order = copy.CompareTo(new decimal(x));
        return order + (copy.Equals(1.00m) ? 10 : 0);
    }

    public static int Array(int x)
    {
        var a = new decimal[] { 7m, new decimal(x) };
        decimal copy = Forward(a, x);
        return copy.CompareTo(a[1]);
    }

    public static int Field(int x)
    {
        var h = new Holder { Amount = new decimal(x) };
        decimal copy = FieldCopy(h, x);
        h.Amount = 9m;
        GC.Collect();
        return copy.CompareTo(new decimal(x));
    }

    public static int Bits(int x)
    {
        var a = new decimal[2];
        a[1] = new decimal(1234567, -1, 42, true, 27);
        decimal copy = Forward(a, 0);
        int[] words = decimal.GetBits(copy);
        if (words[0] != 1234567 || words[1] != -1 || words[2] != 42 ||
            words[3] != unchecked((int)0x801B0000)) return 77;
        return copy.CompareTo(new decimal(x));
    }

    public static int SignedZero(int x)
    {
        var h = new Holder { Amount = new decimal(0, 0, 0, true, 28) };
        decimal copy = FieldCopy(h, -1);
        h.Amount = new decimal(x);
        int[] words = decimal.GetBits(copy);
        if (words[0] != 0 || words[1] != 0 || words[2] != 0 ||
            words[3] != unchecked((int)0x801C0000)) return 77;
        return copy.Equals(h.Amount) ? 1 : 0;
    }

    public static int Parameter(int x)
    {
        decimal copy = ParameterCopy(new decimal(x), 1.00m, x);
        return copy.Equals(new decimal(x)) ? 1 : 0;
    }

    public static int Bounds(int x)
    {
        try { return ArrayCopy(new decimal[1], 0).CompareTo(new decimal(x)); }
        catch (IndexOutOfRangeException) { return 17; }
    }

    public static int Null(int x)
    {
        try { return FieldCopy(null, -1).CompareTo(new decimal(x)); }
        catch (NullReferenceException) { return 13; }
    }

    static decimal Blocked;
    public static int StaticField(int x)
    {
        Blocked = LocalCopy(x);
        return Blocked.CompareTo(new decimal(x));
    }

    static int[] Inputs => [0,1,-1,int.MinValue,int.MaxValue];

    static void Row(Converter<int,int> test)
    {
        var m = test.Method;
        Console.WriteLine("Entry\t" + m.Name + "\t" + string.Join("\t", System.Array.ConvertAll(Inputs, test)));
        var il = m.GetMethodBody().GetILAsByteArray();
        for (int i = 0; i + 4 < il.Length; ++i)
        {
            if (il[i] != 0x28 || il[i+4] != 0x0A) continue;
            int token = BitConverter.ToInt32(il, i+1);
            var target = m.Module.ResolveMethod(token);
            if (target.DeclaringType != typeof(decimal) || target.IsStatic ||
                (target.Name != "CompareTo" && target.Name != "Equals")) continue;
            if (target.GetParameters().Length != 1 ||
                target.GetParameters()[0].ParameterType != typeof(decimal)) throw new Exception(m.Name);
            Console.Error.WriteLine($"{m.Name}\t{m.MetadataToken:X8}\tIL_{i:X4}\t{token:X8}\t" +
                                    $"{target.MetadataToken:X8}\t{target.Name}");
        }
    }

    public static void Main(string[] args)
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        if (args.Length != 0)
        {
            foreach (var method in typeof(Entry).GetMethods(System.Reflection.BindingFlags.NonPublic |
                                                          System.Reflection.BindingFlags.Static))
            {
                if (!method.Name.EndsWith("Copy")) continue;
                var il = method.GetMethodBody().GetILAsByteArray();
                if (method.ReturnType != typeof(decimal) || il[^6] != 0x71 || il[^1] != 0x2A ||
                    method.Module.ResolveType(BitConverter.ToInt32(il, il.Length - 5)) != typeof(decimal))
                    throw new Exception(method.Name);
                Console.WriteLine($"{method.Name}\t{method.MetadataToken:X8}\t" + Convert.ToHexString(il));
            }
            return;
        }
        Console.Error.WriteLine(typeof(decimal).Assembly.Location);
        Console.WriteLine("Entry\tStaticField\t" + string.Join("\t", System.Array.ConvertAll(Inputs, StaticField)));
        Row(Compare);
        Row(Array);
        Row(Field);
        Row(Bits);
        Row(SignedZero);
        Row(Parameter);
        Row(Bounds);
        Row(Null);
    }
}
"""


def operands(name, x):
    n = f"{x}m"
    local = n if x < 0 else "1.00m"
    return {
        "Compare": [("CompareTo", local, n), ("Equals", local, "1.00m")],
        "Array": [("CompareTo", "1.00m" if x < 0 else n, "9m")],
        "Field": [("CompareTo", local, n)],
        "Bits": [("CompareTo", "new decimal(1234567,-1,42,true,27)", n)],
        "SignedZero": [("Equals", "new decimal(0,0,0,true,28)", n)],
        "Parameter": [("Equals", "1.00m" if x == 0 else n, n)],
        "Bounds": [("CompareTo", "0m", n)],
        "Null": [("CompareTo", "0m", n)],
    }[name]


def verify_copies(args):
    out = args.out.resolve()
    caller = out / "caller/bin/Release/net10.0/DecimalReturn.dll"
    raw = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", caller, "dump"], timeout=90)
    (out / "copies.tsv").write_bytes(raw)
    methods = {name: (token, bytes.fromhex(il)) for name, token, il in fields.proof.rows(out / "copies.tsv")}
    require(set(methods) == {"ArrayCopy", "LocalCopy", "FieldCopy", "ParameterCopy"}, "copy methods")
    # Join the exact ldobj/ret helpers from the oracle to their actual call sites.
    expected = {
        "Compare": ("Compare", "LocalCopy"),
        "Field": ("Field", "FieldCopy"),
        "SignedZero": ("SignedZero", "FieldCopy"),
        "Parameter": ("Parameter", "ParameterCopy"),
        "Array": ("Forward", "ArrayCopy"),
        "Bits": ("Forward", "ArrayCopy"),
        "Bounds": ("Bounds", "ArrayCopy"),
        "Null": ("Null", "FieldCopy"),
    }
    wanted = Counter({("Entry::" + parent, methods[method][0], "Entry::" + entry): len(INPUTS)
                      for entry, (parent, method) in expected.items()})
    tokens = {token for token, _ in methods.values()}
    actual = Counter((r[0], r[3], r[4]) for r in fields.proof.rows(out / "returned.dispatch.tsv")
                     if r[2] == "28" and r[3] in tokens)
    require(actual == wanted, "copy helper dispatch mismatch")
    print("PASS", sum(actual.values()), "copy helper calls", flush=True)

    # Keep the original operand and return type, replacing only the address producer.
    # In particular the two bad sources have the correct stack height at ldobj.
    image = caller.read_bytes()
    images = [args.runtime.resolve() / k for k in IMAGES]
    for label, name, entry, address in (("unassigned", "LocalCopy", "Compare", b"\x12\x00"),
                                        ("wrongtype", "ParameterCopy", "Parameter", b"\x0F\x02")):
        token, body = methods[name]
        start = image.index(body)
        require(image.count(body) == 1 and len(body) >= 8 and body[-6] == 0x71 and body[-1] == 0x2A,
                "unexpected helper layout")
        sample = bytearray(image)
        if label == "unassigned":
            require(start >= 12 and image[start-12:start-10] == b"\x13\x30" and
                    int.from_bytes(image[start-8:start-4], "little") == len(body), "unexpected locals header")
            sample[start-12] &= ~0x10  # clear InitLocals before taking ldloca.s 0
        sample[start:start+len(body)-6] = bytes(len(body)-8) + address
        path = out / (label + ".dll")
        path.write_bytes(sample)
        result, trace, managed = invoke(args.hosts.resolve(), out, label, images, path, {entry: [0] * len(INPUTS)})
        log = (out / (label + ".priority_plain.log")).read_text(encoding="utf-8")
        require(all(result[entry, x] == (-2147483648, 3) for x in INPUTS) and
                log.count(f"0x{token} IL_{len(body)-6:04X}:") == len(INPUTS) and not trace and
                not managed.read_bytes(), "expected rejection at ldobj " + label)
        print("PASS", label, len(INPUTS), "rows per host", "status 3", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--before", type=Path)
    args = parser.parse_args()
    fields.verify(args, assembly="DecimalReturn", source=SOURCE, values=operands,
                  faults=("Bounds", "Null"), count=8, label_name="returned", script=__file__)
    verify_copies(args)
