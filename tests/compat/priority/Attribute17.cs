#nullable disable
using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;

internal sealed class LocalConstant : CustomConstantAttribute
{
    public LocalConstant() { }
    public override object Value => null;
}

public static class ConstantAttributeCases
{
    public static int DecimalSigned(int x)
    {
        var item = new DecimalConstantAttribute(17, 1, x, -1, 7);
        int[] words = decimal.GetBits(item.Value);
        if (words[0] != 7 || words[1] != -1 || words[2] != x) return -1;
        return words[3] ^ x;
    }

    public static int DecimalUnsigned(int x)
    {
        var item = new DecimalConstantAttribute(28, 0, 0xFFFFFFFFu, (uint)x, 4u);
        int[] words = decimal.GetBits(item.Value);
        if (words[0] != 4 || words[1] != x || words[2] != -1) return -2;
        return words[3] ^ x;
    }

    public static int DecimalInvalid(int x)
    {
        try { _ = new DecimalConstantAttribute(29, 0, 0, 0, x); }
        catch (ArgumentOutOfRangeException) { return x ^ 11; }
        return -1;
    }

    public static int DateTicks(int x)
    {
        long ticks = 4294967296L + x;
        var item = new DateTimeConstantAttribute(ticks);
        object first = item.Value;
        object later = item.Value;
        object equal = new DateTimeConstantAttribute(ticks).Value;
        object distinct = new DateTimeConstantAttribute(ticks + 4294967296L).Value;
        return (object.ReferenceEquals(first, later) ? 1 : 0) |
               (object.Equals(first, equal) ? 2 : 0) |
               (object.Equals(first, distinct) ? 4 : 0);
    }

    public static int DateRange(int x)
    {
        long ticks = x < 0 ? -1L : x == 0 ? 3155378975999999999L : 3155378976000000000L;
        try { return new DateTimeConstantAttribute(ticks).Value == null ? -1 : 1; }
        catch (ArgumentOutOfRangeException) { return x ^ 17; }
    }

    public static int CustomBase(int x)
    {
        var item = new LocalConstant();
        return item == null ? -1 : x ^ 23;
    }

    public static int TransformNames(int x)
    {
        var names = new string[3];
        names[0] = "First";
        var tuple = new TupleElementNamesAttribute(names);
        IList<string> view = tuple.TransformNames;
        if (view.Count != 3 || !view.IsReadOnly || view[1] != null) return -1;
        view[1] = "Second";
        names[0] = null;
        if (view[0] != null || names[1] != "Second") return -2;
        try { return view[x < 0 ? -1 : 3] == null ? -3 : -4; }
        catch (ArgumentOutOfRangeException) { return x ^ 5; }
    }
}
