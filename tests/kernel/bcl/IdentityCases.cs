using System;
using System.Runtime.CompilerServices;

namespace Nova.Tests;

public static class IdentityCases
{
    private sealed class Cell
    {
        public int Number;
        public override int GetHashCode() => Number;
        public Cell Copy() => (Cell)MemberwiseClone();
    }

    public static int Stable(int x)
    {
        var value = new Cell { Number = x };
        int first = RuntimeHelpers.GetHashCode(value);
        GC.Collect();
        value.Number++;
        return first == RuntimeHelpers.GetHashCode(value) ? value.Number : -93;
    }

    public static int Null(int x) => RuntimeHelpers.GetHashCode(null) + x;

    public static int Cloned(int x)
    {
        var a = new Cell { Number = x };
        int first = RuntimeHelpers.GetHashCode(a);
        var b = a.Copy();
        int second = RuntimeHelpers.GetHashCode(b);
        b.Number++;
        GC.Collect();
        if (first != RuntimeHelpers.GetHashCode(a)) return -96;
        if (second != RuntimeHelpers.GetHashCode(b)) return -97;
        return a.Number + b.Number;
    }

    public static int Interleaved(int x)
    {
        object a = new int[1];
        object b = new int[2];
        int first = RuntimeHelpers.GetHashCode(a);
        int second = RuntimeHelpers.GetHashCode(b);
        GC.Collect();
        if (first != RuntimeHelpers.GetHashCode(a)) return -94;
        if (second != RuntimeHelpers.GetHashCode(b)) return -95;
        return x;
    }
}
