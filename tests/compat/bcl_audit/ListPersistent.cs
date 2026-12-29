using System;
using System.Collections.Generic;

public static class Entry
{
    private sealed class Holder
    {
        public int Prefix;
        public List<int> Left;
        public int Middle;
        public List<int> Right;
        public bool Match(int value)
        {
            GC.Collect(0);
            return value == Prefix && Left[0] == value;
        }
    }

    private static Holder first, second;
    private static bool Throw(int value)
    {
        if (value == 4) throw new InvalidOperationException();
        return value == 2;
    }

    public static int Aliases(int x)
    {
        var decoy = new List<int> { 42, x };
        if (first == null)
        {
            first = new Holder { Prefix = 8, Middle = 7, Left = new List<int> { 8, 9 } };
            second = new Holder { Prefix = 5, Middle = 6, Left = new List<int> { 5 } };
            first.Right = first.Left;
            second.Right = first.Left;
        }
        GC.Collect();
        var saved = second.Right;
        first.Left.Add(x);
        if (first.Right != saved || second.Left == first.Left) return -101;
        second.Left.Add(3);
        first.Right.EnsureCapacity(12);
        GC.Collect(1);
        int p = saved.FindIndex(new Predicate<int>(first.Match));
        return (p + 1) * 10000 + saved.Count * 100 + first.Left.Capacity + second.Left.Count +
               first.Middle * 19 + second.Middle + decoy[0] + second.Right.LastIndexOf(x);
    }

    public static int Replace(int x)
    {
        var old = second.Right;
        first.Left = new List<int> { x, 77 };
        first.Right = null;
        GC.Collect(0);
        if (old == first.Left || first.Right != null) return -102;
        first.Left[0] = first.Left[1];
        GC.Collect();
        old.Add(12);
        second.Right.TrimExcess();
        return first.Left[0] + second.Right.Count * 100 + old.Capacity;
    }

    public static int Partial(int x)
    {
        second.Right = new List<int> { 2, 3, 4, x };
        first.Right = second.Right;
        return first.Right.RemoveAll(new Predicate<int>(Throw));
    }

    public static int Recover(int x)
    {
        GC.Collect();
        if (first.Right != second.Right) return -103;
        var a = second.Right;
        int state = a[0] * 10000 + a[1] * 1000 + a[2] * 100 + a.Count;
        first.Right.Add(1);
        return state + second.Right.Count * 10;
    }

    public static int Reclaim(int x)
    {
        first.Right = null;
        second.Right = null;
        GC.Collect();
        second.Right = new List<int>(300000) { x };
        GC.Collect(0);
        return second.Right.Count + second.Right.Capacity;
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] input = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int, int>[] { Aliases, Replace, Partial, Recover, Reclaim })
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(input, x =>
            {
                try { return run(x); }
                catch (InvalidOperationException) when (run == Partial) { return 0; }
            })));
    }
}
