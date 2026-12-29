#nullable disable
using System;
using System.Linq;

public static class Linq29Cases
{
    public static int LargeSum(int x)
    {
        var a = new long[3];
        a[0] = 1L << 52;
        a[1] = x;
        a[2] = (long)x << 19;
        long sum = a.Sum();
        return unchecked((int)(sum ^ (sum >> 32)));
    }

    public static int SignedBounds(int x)
    {
        var a = new long[4];
        a[0] = (long)x << 32;
        a[1] = long.MinValue + 71;
        a[2] = long.MaxValue - 53;
        a[3] = x;
        long lo = a.Min();
        a[1] = 1;
        GC.Collect();
        long hi = a.Max();
        return unchecked((int)(lo ^ (hi >> 31) ^ a.Min() ^ (a.Min() >> 32)));
    }

    public static int FractionalAverage(int x)
    {
        var a = new long[3];
        a[0] = (long)x << 20;
        a[1] = -17;
        a[2] = 4;
        long bits = BitConverter.DoubleToInt64Bits(a.Average());
        return unchecked((int)(bits ^ (bits >> 32)));
    }

    public static int Empty(int x)
    {
        var a = new long[0];
        int h = x ^ (int)a.Sum();
        try { a.Min(); }
        catch (InvalidOperationException) { h ^= 1; }
        try { a.Max(); }
        catch (InvalidOperationException) { h ^= 2; }
        try { a.Average(); }
        catch (InvalidOperationException) { h ^= 4; }
        return h;
    }

    public static int NullSource(int x)
    {
        long[] a = null;
        int h = x;
        try { a.Sum(); }
        catch (ArgumentNullException e) { if (e.ParamName == "source") h ^= 1; }
        try { a.Average(); }
        catch (ArgumentNullException) { h ^= 2; }
        try { a.Min(); }
        catch (ArgumentNullException) { h ^= 4; }
        try { a.Max(); }
        catch (ArgumentNullException) { h ^= 8; }
        return h;
    }

    public static int CheckedTotals(int x)
    {
        var a = new long[3];
        a[0] = long.MaxValue;
        a[1] = 1;
        a[2] = -1;
        int h = x;
        try { a.Sum(); }
        catch (OverflowException) { h ^= 1; }
        try { a.Average(); }
        catch (OverflowException) { h ^= 2; }
        a[0] = long.MinValue;
        a[1] = -1;
        a[2] = 1;
        try { a.Sum(); }
        catch (OverflowException) { h ^= 4; }
        try { a.Average(); }
        catch (OverflowException) { h ^= 8; }
        return h;
    }
}
