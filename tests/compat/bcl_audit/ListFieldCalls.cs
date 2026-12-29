using System;
using System.Collections.Generic;

public static class Entry
{
    private class Owner
    {
        public List<int> Items;
        public virtual List<int> Swap(List<int> next)
        {
            var prior = Items;
            Items = next;
            GC.Collect();
            return prior;
        }

        public List<int> Read()
        {
            GC.Collect(1);
            return Items;
        }

        public List<int> ReplaceAndThrow(List<int> values)
        {
            Items = values;
            try { Items.RemoveAll(new Predicate<int>(Fails)); }
            finally { GC.Collect(); }
            return Items;
        }
    }

    private sealed class Child : Owner
    {
        public List<int> Alias;
        public Child(List<int> value)
        {
            Items = value;
            Alias = value;
        }

        public override List<int> Swap(List<int> next)
        {
            Alias = null;
            var prior = base.Swap(next);
            Alias = Items;
            GC.Collect(0);
            return prior;
        }

        public bool Match(int x)
        {
            var old = Swap(new List<int> { x });
            GC.Collect();
            return old[0] == x;
        }
    }

    private static List<int> Pass(List<int> list)
    {
        GC.Collect();
        return list;
    }

    private static bool Fails(int value)
    {
        if (value == 4) throw new InvalidOperationException();
        return value == 2;
    }

    public static int SwapAlias(int x)
    {
        var a = new List<int> { x, 13 };
        var b = new List<int> { 41 };
        var item = new Child(a);
        Owner root = item;
        var previous = root.Swap(b);
        if (previous != a || item.Alias != b || root.Items != b) return -101;
        root.Read().Add(17);
        b.Add(x);
        previous.Add(23);
        if (previous == b) return -102;
        return item.Alias[1] * 100 + root.Read().Count * 10 + previous[2];
    }

    public static int NullFlow(int x)
    {
        var item = new Child(null);
        Owner root = item;
        if (root.Swap(new List<int> { x }) != null) return -103;
        var previous = root.Swap(null);
        if (item.Alias != null) return -104;
        try { return root.Read().Count; }
        catch (NullReferenceException) { return previous[0] + 37; }
    }

    public static int Nested(int x)
    {
        var item = new Child(new List<int> { 7, x });
        int index = item.Read().FindIndex(new Predicate<int>(item.Match));
        return item.Alias[0] * 100 + item.Read().Count * 10 + index;
    }

    public static int StaticPass(int x)
    {
        var entry = new List<int> { x };
        var first = Pass(entry);
        var second = Pass(first);
        second.Add(42);
        return (entry == second && entry[1] == 42) ? first[0] : -105;
    }

    private static Owner faulted;
    public static int Unwind(int x)
    {
        faulted = new Child(null);
        return faulted.ReplaceAndThrow(new List<int> { 2, 3, 4, x }).Count;
    }

    public static int ReadBack(int x)
    {
        GC.Collect();
        var alias = faulted.Read();
        faulted.Items = null;
        GC.Collect(0);
        alias.Add(x);
        faulted.Items = alias;
        return alias[0] * 1000 + alias[1] * 100 + alias[2] * 10 + faulted.Read().Count;
    }

    private static void ByRef(ref List<int> list, int x) => list = new List<int> { x };
    public static int Address(int x)
    {
        List<int> values = null;
        ByRef(ref values, x);
        return values[0];
    }

    private static List<long> Wrong(int x) => new List<long> { x };
    public static int OtherType(int x) => Wrong(x).Count;

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] input = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int, int>[] { SwapAlias, NullFlow, Nested, StaticPass, Unwind, ReadBack, Address, OtherType })
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(input, x =>
            {
                try { return run(x); }
                catch (InvalidOperationException) when (run == Unwind) { return 0; }
            })));
    }
}
