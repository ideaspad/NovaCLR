"""Compare checked Decimal[] borrows with the locked .NET 10 implementation."""
import argparse
from pathlib import Path

import decimal_field as fields


SOURCE = r"""
using System;
public static class Entry {
    static decimal Assign(decimal[] array, int x) {
        array[1] = new decimal(x);
        return new decimal(x);
    }
    public static int Compare(int x) {
        var a = new decimal[] { 9m, new decimal(x), 7m };
        return a[a.Length - 2].CompareTo(0m);
    }
    public static int Equal(int x) {
        var a = new decimal[] { new decimal(x), 1.00m };
        return a[1].Equals(a[0]) ? 1 : 0;
    }
    public static int AfterWrite(int x) {
        var a = new decimal[] { -2m, 2m };
        return a[1].CompareTo(Assign(a, x));
    }
    public static int AfterAlias(int x) {
        var a = new decimal[] { 9m, -2m };
        var alias = a;
        int same = a[1].Equals(Assign(alias, x)) ? 100 : 0;
        return same + a[1].CompareTo(0m);
    }
    public static int Empty(int x) {
        return (new decimal[1])[0].CompareTo(new decimal(x));
    }
    static decimal Collect(int x) {
        GC.Collect();
        return new decimal(x);
    }
    public static int Root(int x) {
        return new decimal[] { 1.00m }[0].CompareTo(Collect(x));
    }
    public static int Copy(int x) {
        var a = new decimal[2];
        a[0] = new decimal(1234567,-1,42,true,27);
        a[1] = a[0];
        a[0] = new decimal(x);
        int[] words = decimal.GetBits(a[1]);
        if (words[0] != 1234567 || words[1] != -1 || words[2] != 42 ||
            words[3] != unchecked((int)0x801B0000)) return 777;
        return a[1].CompareTo(a[0]);
    }
    static decimal[] Blocked;
    public static int StaticField(int x) {
        Blocked = new decimal[] { new decimal(x) };
        return Blocked[0].CompareTo(1m);
    }
    public static int Null(int x) {
        decimal[] a = null;
        try { return a[0].CompareTo(new decimal(x)); }
        catch (NullReferenceException) { return 7; }
    }
    public static int Bounds(int x) {
        var a = new decimal[2];
        try { return a[x < 0 ? -1 : 2].CompareTo(Assign(a, x)); }
        catch (IndexOutOfRangeException) { return 13; }
    }
    public static int ZeroLength(int x) {
        var a = new decimal[0];
        try { return a[0].CompareTo(new decimal(x)); }
        catch (IndexOutOfRangeException) { return 17; }
    }
    static void Row(Converter<int,int> test) {
        int[] inputs = [0,1,-1,int.MinValue,int.MaxValue];
        var m = test.Method;
        Console.WriteLine("Entry\t" + m.Name + "\t" + string.Join("\t", Array.ConvertAll(inputs, test)));
        var il = m.GetMethodBody().GetILAsByteArray();
        bool borrowed = false;
        for (int i=0; i+4<il.Length; ++i) {
            int token = BitConverter.ToInt32(il, i+1);
            if (il[i] == 0x8F && il[i+4] == 1 && m.Module.ResolveType(token) == typeof(decimal))
                borrowed = true;
            if (il[i] != 0x28 || il[i+4] != 0x0A) continue;
            var target = m.Module.ResolveMethod(token);
            if (target.DeclaringType != typeof(decimal) || target.IsStatic ||
                (target.Name != "CompareTo" && target.Name != "Equals")) continue;
            if (!borrowed || target.GetParameters().Length != 1 ||
                target.GetParameters()[0].ParameterType != typeof(decimal)) throw new Exception(m.Name);
            Console.Error.WriteLine($"{m.Name}\t{m.MetadataToken:X8}\tIL_{i:X4}\t{token:X8}\t" +
                                    $"{target.MetadataToken:X8}\t{target.Name}");
            borrowed = false;
        }
    }
    public static void Main() {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(decimal).Assembly.Location);
        int[] xs = [0,1,-1,int.MinValue,int.MaxValue];
        Console.WriteLine("Entry\tStaticField\t" + string.Join("\t", Array.ConvertAll(xs, StaticField)));
        Row(Compare); Row(Equal); Row(AfterWrite); Row(AfterAlias); Row(Empty);
        Row(Root); Row(Copy); Row(Null); Row(Bounds); Row(ZeroLength);
    }
}
"""


def operands(name, x):
    source = {"Copy": "Across", "Bounds": "Null", "ZeroLength": "Null"}.get(name, name)
    return fields.operands(source, x)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--before", type=Path)
    fields.verify(parser.parse_args(), assembly="DecimalArray", source=SOURCE, values=operands,
                  faults=("Null", "Bounds", "ZeroLength"), count=10, label_name="arrays", script=__file__)
