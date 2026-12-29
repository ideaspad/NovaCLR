using System;
using System.Collections.Generic;

public static class Entry
{
    public static int Present(int x) => Comparer<int?>.Default.Compare(x, 7);

    public static int Nulls(int x)
    {
        var order = Comparer<int?>.Default;
        return order.Compare(null, x) + 7 * order.Compare(x, null) + 31 * order.Compare(null, null);
    }

    private static int Compare(IComparer<int?> order, int? x, int? y)
    {
        GC.Collect();
        return order.Compare(x, y);
    }

    public static int View(int x)
    {
        IComparer<int?> order = Comparer<int?>.Default;
        return Compare(order, x < 0 ? null : x, x == 0 ? null : x >> 1);
    }

    public static int Same(int x)
    {
        var order = Comparer<int?>.Default;
        GC.Collect();
        return ReferenceEquals(order, Comparer<int?>.Default) &&
            !ReferenceEquals(order, Comparer<int>.Default) && !ReferenceEquals(order, Comparer<long?>.Default)
            ? order.Compare(x, x) : 97;
    }

    public static int Shared(int x)
    {
        var order = Comparer<int?>.Default;
        return order.Compare(x, 1) + 7 * Comparer<int>.Default.Compare(1, x);
    }

    public static int I1(int x)
    {
        var order = Comparer<sbyte?>.Default;
        sbyte? value = (sbyte)x;
        return order.Compare(value, sbyte.MinValue) + 7 * order.Compare(value, sbyte.MaxValue)
            + 31 * order.Compare(value, value) + 97 * order.Compare(null, value);
    }

    public static int U1(int x)
    {
        var order = Comparer<byte?>.Default;
        byte? value = (byte)x;
        return order.Compare(value, byte.MinValue) + 7 * order.Compare(value, byte.MaxValue)
            + 31 * order.Compare(value, value) + 97 * order.Compare(null, value);
    }

    public static int I2(int x)
    {
        var order = Comparer<short?>.Default;
        short? value = (short)x;
        return order.Compare(value, short.MinValue) + 7 * order.Compare(value, short.MaxValue)
            + 31 * order.Compare(value, value) + 97 * order.Compare(null, value);
    }

    public static int U2(int x)
    {
        var order = Comparer<ushort?>.Default;
        ushort? value = (ushort)x;
        return order.Compare(value, ushort.MinValue) + 7 * order.Compare(value, ushort.MaxValue)
            + 31 * order.Compare(value, value) + 97 * order.Compare(null, value);
    }

    public static int I4(int x)
    {
        var order = Comparer<int?>.Default;
        int? value = (int)x;
        return order.Compare(value, int.MinValue) + 7 * order.Compare(value, int.MaxValue)
            + 31 * order.Compare(value, value) + 97 * order.Compare(null, value);
    }

    public static int U4(int x)
    {
        var order = Comparer<uint?>.Default;
        uint? value = (uint)x;
        return order.Compare(value, uint.MinValue) + 7 * order.Compare(value, uint.MaxValue)
            + 31 * order.Compare(value, value) + 97 * order.Compare(null, value);
    }

    public static int I8(int x)
    {
        var order = Comparer<long?>.Default;
        long? value = x < 0 ? long.MinValue + (uint)x : long.MaxValue - x;
        return order.Compare(value, long.MinValue) + 7 * order.Compare(value, long.MaxValue)
            + 31 * order.Compare(value, value) + 97 * order.Compare(null, value);
    }

    public static int U8(int x)
    {
        var order = Comparer<ulong?>.Default;
        ulong? value = (ulong)(long)x;
        return order.Compare(value, ulong.MinValue) + 7 * order.Compare(value, ulong.MaxValue)
            + 31 * order.Compare(value, value) + 97 * order.Compare(null, value);
    }

    public static int Branch(int x)
    {
        IComparer<int?> order = x < 0 ? new Other(x) : Comparer<int?>.Default;
        return Compare(order, x == -1 ? null : x, 1);
    }

    public static int Missing(int x)
    {
        try { return Compare(null, x, null); }
        catch (NullReferenceException) { return x ^ 41; }
    }

    public static int Recover(int x)
    {
        var order = Comparer<int?>.Default;
        int fallback = 0;
        try { return Compare(null, x, null); }
        catch (NullReferenceException) { fallback = x ^ 41; }
        GC.Collect();
        return fallback + 3 * Compare(order, x < 0 ? null : x, 1)
            + (ReferenceEquals(order, Comparer<int?>.Default) ? 0 : 97);
    }

    private static int Unsigned(Comparer<uint?> order, uint? x) => order.Compare(x, uint.MaxValue);

    public static int Relay(int x) => Unsigned(Comparer<uint?>.Default, (uint)x);

    public static int UnsupportedBool(int x) => Comparer<bool?>.Default.Compare(x != 0, false);

    public static int UnsupportedEnum(int x) =>
        Comparer<Mode?>.Default.Compare(x < 0 ? null : (Mode)(x & 3), Mode.High);

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [Nulls, Present, View, Same, Shared, I1, U1, I2, U2, I4, U4, I8, U8,
                                         Branch, Missing, Recover, Relay, UnsupportedBool, UnsupportedEnum];
        foreach (var run in methods)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}

public enum Mode : int { Low = -1, High = 2 }

public sealed class Other : IComparer<int?>
{
    private readonly int seed;

    public Other(int x) { seed = x; }

    public int Compare(int? left, int? right)
    {
        GC.Collect();
        return seed ^ (left.HasValue ? 79 : -41);
    }
}
