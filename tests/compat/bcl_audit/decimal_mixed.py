"""TASK-028 mixed Decimal borrows. Run with --hosts HOSTS --runtime FX --out NEW.
Uses the Windows x64 .NET 10.0.14 oracle and both audit hosts. Fails on any mismatch.
"""
import argparse
from pathlib import Path

import decimal_field as fields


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
        var item = new Holder { Amount = new decimal(x) };
        var a = new decimal[] { 9m, 1.00m };
        int cmp = a[1].CompareTo(item.Amount);
        return cmp + (item.Amount.Equals(a[1]) ? 10 : 0);
    }

    public static int Equal(int x)
    {
        var item = new Holder { Amount = 1.00m };
        var a = new decimal[] { 9m, new decimal(x) };
        return item.Amount.Equals(a[1]) ? 1 : 0;
    }

    public static int Select(int x)
    {
        var item = new Holder { Amount = new decimal(x) };
        var a = new decimal[] { 9m, 1.00m };
        return (x < 0 ? ref item.Amount : ref a[1]).CompareTo(item.Amount);
    }

    public static int Reverse(int x)
    {
        var item = new Holder { Amount = 1.00m };
        var a = new decimal[] { 9m, new decimal(x) };
        return (x < 0 ? ref a[1] : ref item.Amount).Equals(a[1]) ? 1 : 0;
    }

    public static int Bounds(int x)
    {
        var item = new Holder { Amount = new decimal(x) };
        var a = new decimal[1];
        try { return item.Amount.CompareTo(a[1]); }
        catch (IndexOutOfRangeException) { return 17; }
    }

    public static int Null(int x)
    {
        Holder item = null;
        var a = new decimal[] { new decimal(x) };
        try { return a[0].CompareTo(item.Amount); }
        catch (NullReferenceException) { return 13; }
    }

    static decimal Blocked;
    public static int StaticField(int x)
    {
        var a = new decimal[] { new decimal(x) };
        return (x < 0 ? ref a[0] : ref Blocked).CompareTo(a[0]);
    }

    static int[] Inputs => [0,1,-1,int.MinValue,int.MaxValue];
    static void Row(Converter<int,int> test, bool array, bool field)
    {
        var m = test.Method;
        Console.WriteLine("Entry\t" + m.Name + "\t" + string.Join("\t", Array.ConvertAll(Inputs, test)));
        var il = m.GetMethodBody().GetILAsByteArray();
        int amount = typeof(Holder).GetField("Amount").MetadataToken;
        bool elementAddress = false, fieldAddress = false;
        for (int i = 0; i+4 < il.Length; ++i)
        {
            int token = BitConverter.ToInt32(il, i+1);
            if (il[i] == 0x7C && token == amount) fieldAddress = true;
            if (il[i] == 0x8F && il[i+4] == 1 && m.Module.ResolveType(token) == typeof(decimal))
                elementAddress = true;
            if (il[i] != 0x28 || il[i+4] != 0x0A) continue;
            var target = m.Module.ResolveMethod(token);
            if (target.DeclaringType != typeof(decimal) || target.IsStatic ||
                (target.Name != "CompareTo" && target.Name != "Equals")) continue;
            if (m.Name == nameof(Compare) && target.Name == "Equals") { array = false; field = true; }
            if (array != elementAddress || field != fieldAddress || target.GetParameters().Length != 1 ||
                target.GetParameters()[0].ParameterType != typeof(decimal)) throw new Exception(m.Name);
            elementAddress = fieldAddress = false;
            Console.Error.WriteLine($"{m.Name}\t{m.MetadataToken:X8}\tIL_{i:X4}\t{token:X8}\t" +
                                    $"{target.MetadataToken:X8}\t{target.Name}");
        }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(decimal).Assembly.Location);
        Console.WriteLine("Entry\tStaticField\t" + string.Join("\t", Array.ConvertAll(Inputs, StaticField)));
        Row(Compare, true, false);
        Row(Equal, false, true);
        Row(Select, true, true);
        Row(Reverse, true, true);
        Row(Bounds, false, true);
        Row(Null, true, false);
    }
}
"""


def operands(name, x):
    n = f"{x}m"
    return {
        "Compare": [("CompareTo", "1.00m", n), ("Equals", n, "1.00m")],
        "Equal": [("Equals", "1.00m", n)],
        "Select": [("CompareTo", n if x < 0 else "1.00m", n)],
        "Reverse": [("Equals", n if x < 0 else "1.00m", n)],
        "Bounds": [("CompareTo", n, "0m")],
        "Null": [("CompareTo", n, "0m")],
    }[name]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.set_defaults(before=None)
    fields.verify(parser.parse_args(), assembly="DecimalMixed", source=SOURCE, values=operands,
                  faults=("Null", "Bounds"), count=6, label_name="mixed", script=__file__)
