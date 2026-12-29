using System;
using System.Collections.Generic;

public enum Plain : int { Low = int.MinValue, High = int.MaxValue }

public static class Entry
{
    public static int Direct(int x) => Comparer<int>.Default.Compare(x, int.MinValue)
        + 7 * Comparer<int>.Default.Compare(x, int.MaxValue) + 31 * Comparer<int>.Default.Compare(x, x);

    public static int View(int x)
    {
        IComparer<int> value = Comparer<int>.Default;
        GC.Collect();
        return value.Compare(x, x >> 1);
    }

    private static IComparer<int> Relay(IComparer<int> value)
    {
        GC.Collect();
        return value;
    }

    private static int Compare(IComparer<int> value, int x) => value.Compare(x, 7);

    public static int Branch(int x)
    {
        IComparer<int> value = x < 0 ? new Reverse(x) : Comparer<int>.Default;
        return Compare(Relay(value), x);
    }

    public static int Missing(int x)
    {
        try { return Compare(null, x); }
        catch (NullReferenceException) { return Compare(Comparer<int>.Default, x) ^ 71; }
    }

    public static int Distinct(int x)
    {
        IComparer<int> value = Comparer<int>.Default;
        GC.Collect();
        return ReferenceEquals(value, Comparer<int>.Default) &&
               !ReferenceEquals(value, Comparer<uint>.Default) &&
               !ReferenceEquals(value, Comparer<Plain>.Default) &&
               !ReferenceEquals(value, EqualityComparer<int>.Default)
            ? value.Compare(x, 0) : -719;
    }

    public static int FromCollection(int x)
    {
        var values = new SortedSet<int>((IComparer<int>)null);
        GC.Collect();
        return values.Comparer.Compare(x, 0);
    }

    public static int Reuse(int x)
    {
        IComparer<int> order = Comparer<int>.Default;
        var values = new SortedSet<int>(order) { x, 0, 17 };
        GC.Collect();
        return ReferenceEquals(order, values.Comparer)
            ? order.Compare(values.Min, values.Max) ^ values.Comparer.Compare(x, values.Max) : -521;
    }

    public static int Unsigned(int x) => Comparer<uint>.Default.Compare((uint)x, 7);
    public static int Enum(int x) => Comparer<Plain>.Default.Compare((Plain)x, Plain.High);
    public static int Custom(int x) => Compare(new Reverse(x), x);

    public static int UnsupportedCollection(int x)
    {
        IComparer<int> order = x < 0 ? new Reverse(x) : Comparer<int>.Default;
        return new SortedSet<int>(order).Count;
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [FromCollection, Direct, View, Branch, Missing, Distinct, Reuse, Unsigned, Enum, Custom, UnsupportedCollection];
        foreach (var run in methods)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}

public sealed class Reverse : IComparer<int>
{
    private readonly int seed;

    public Reverse(int value) { seed = value; }

    public int Compare(int x, int y) => 421;

    int IComparer<int>.Compare(int x, int y)
    {
        GC.Collect();
        return seed ^ (x < y ? 13 : -31);
    }
}
