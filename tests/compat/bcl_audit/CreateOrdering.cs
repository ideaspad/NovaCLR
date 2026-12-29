using System;
using System.Collections.Generic;

public static class Entry
{
    private static int Reverse(int x, int y) => x > y ? -11 : x < y ? 7 : 0;
    public static int Direct(int x) => Comparer<int>.Create(new Comparison<int>(Reverse)).Compare(x, 1);
    public static int Lambda(int x) => Comparer<int>.Create(static (a, b) => (a ^ b) + 17).Compare(x, 7);

    private static IComparer<int> Relay(IComparer<int> item)
    {
        GC.Collect();
        return item;
    }

    public static int View(int x)
    {
        IComparer<int> value = Comparer<int>.Create(Reverse);
        return Relay(value).Compare(1, x);
    }

    public static int Instance(int x)
    {
        var value = Comparer<int>.Create(new Offset(x).Compare);
        GC.Collect();
        return value.Compare(0, 13);
    }

    public static int Closure(int x)
    {
        int captured = x;
        var value = Comparer<int>.Create((a, b) => captured + a - b);
        captured ^= 43;
        GC.Collect();
        return Relay(value).Compare(7, 97);
    }

    public static int Branch(int x)
    {
        Comparer<int> value = x < 0 ? Comparer<int>.Default : Comparer<int>.Create(Reverse);
        return value.Compare(x, 7);
    }

    public static int Distinct(int x)
    {
        var callback = new Comparison<int>(Reverse);
        var value = Comparer<int>.Create(callback);
        var other = Comparer<int>.Create(callback);
        return ReferenceEquals(value, Relay(value)) && !ReferenceEquals(value, other)
            && !ReferenceEquals(value, Comparer<int>.Default) ? value.Compare(x, 0) : 3023;
    }

    private static int Raise(int x, int y) => throw new ArgumentException();
    public static int Error(int x)
    {
        try { return Comparer<int>.Create(Raise).Compare(x, 0); }
        catch (ArgumentException) { return x ^ 719; }
    }

    public static int Missing(int x)
    {
        try { return Comparer<int>.Create(null).Compare(x, 0); }
        catch (ArgumentNullException error) { return error.ParamName == "comparison" ? x ^ 37 : -811; }
    }

    public static int Multicast(int x)
    {
        var listener = new Offset(x);
        Comparison<int> callback = listener.Compare;
        callback += Reverse;
        return Comparer<int>.Create(callback).Compare(x, 0) + 13 * listener.Count;
    }

    private static int Nested(int left, int right) => 53 * Comparer<int>.Default.Compare(left, right);

    private static Comparer<int> Identity(Comparer<int> value)
    {
        GC.Collect();
        return value;
    }

    public static int Reenter(int x) => Identity(Comparer<int>.Create(Nested)).Compare(x, 1);

    public static int UnsupportedCollection(int x)
    {
        Comparer<int> order = x < 0 ? Comparer<int>.Default : Comparer<int>.Create(Reverse);
        return new SortedSet<int>(order).Count;
    }

    public static int OtherDelegate(int x) => new Func<int, int, int>(Reverse)(x, 1);
    public static int Unsigned(int x) => Comparer<uint>.Default.Compare((uint)x, 1);
    public static int Default(int x) => Comparer<int>.Default.Compare(x, 1);

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [Direct, View, Instance, Closure, Lambda, Branch, Distinct, Error, Missing, Multicast, Reenter, Default, UnsupportedCollection, OtherDelegate, Unsigned];
        foreach (var run in methods)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}

public sealed class Offset
{
    private readonly int seed;
    public int Count;

    public Offset(int value) { seed = value; }

    public int Compare(int a, int b)
    {
        GC.Collect();
        ++Count;
        return (a - b) ^ seed;
    }
}
