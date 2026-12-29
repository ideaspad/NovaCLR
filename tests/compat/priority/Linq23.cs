#nullable disable
using System;
using E = System.Linq.Enumerable;

public static class Linq23Cases
{
    private sealed class Visitor
    {
        public int Trace;
        public int Key(int n)
        {
            Trace = unchecked(Trace * 7 + n);
            return n & 3;
        }
        public int Index(int n, int i)
        {
            Trace = unchecked(Trace * 31 + i + n);
            return unchecked(n * 11 - i);
        }
        public bool Filter(int n, int i)
        {
            Trace = unchecked(Trace * 31 + i + n);
            return ((n ^ i) & 1) == 0;
        }
        public bool Before(int n, int i)
        {
            Trace = unchecked(Trace * 31 + i);
            if (i > 2) throw new InvalidOperationException();
            return i < 2;
        }
        public int Fail(int n)
        {
            Trace++;
            if (n == 5) throw new FormatException();
            return n;
        }
    }

    private static int[] Data(int x)
    {
        var a = new int[5];
        a[0] = 1;
        a[1] = 5;
        a[2] = 2;
        a[3] = x;
        a[4] = 6;
        return a;
    }

    private static int Fold(int[] a)
    {
        int h = a.Length;
        for (int i = 0; i < a.Length; ++i) h = unchecked(h * 37 + a[i]);
        return h;
    }

    public static int Unique(int x)
    {
        var v = new Visitor();
        var a = Data(x);
        var q = E.DistinctBy(a, v.Key);
        if (v.Trace != 0) return -1;
        int first = Fold(E.ToArray(q));
        a[1] = 3;
        GC.Collect();
        return unchecked(first * 13 + Fold(E.ToArray(q)) + Fold(E.ToArray(E.DistinctBy(a, v.Key, null))) * 7 + v.Trace);
    }

    public static int Combined(int x)
    {
        var v = new Visitor();
        var a = Data(x);
        var b = Data(3);
        var q = E.UnionBy(a, b, v.Key);
        int n;
        if (E.TryGetNonEnumeratedCount(q, out n) || n != 0 || v.Trace != 0) return -1;
        b[2] = 4;
        GC.Collect();
        return unchecked(Fold(E.ToArray(q)) + Fold(E.ToArray(E.UnionBy(b, a, v.Key, null))) * 7 + v.Trace);
    }

    public static int Common(int x)
    {
        var v = new Visitor();
        var keys = E.Select(Data(x), v.Key);
        var q = E.IntersectBy(Data(3), keys, v.Key);
        if (v.Trace != 0) return -1;
        return unchecked(Fold(E.ToArray(q)) + Fold(E.ToArray(E.IntersectBy(Data(x), E.Range(0, 3), v.Key, null))) * 5 + v.Trace);
    }

    public static int Excluded(int x)
    {
        var v = new Visitor();
        var q = E.ExceptBy(Data(x), E.Repeat(1, 3), v.Key);
        return unchecked(Fold(E.ToArray(q)) + Fold(E.ToArray(E.ExceptBy(Data(3), Data(x), v.Key, null))) * 19 + v.Trace);
    }

    public static int Indexed(int x)
    {
        var v = new Visitor();
        var q = E.Select(E.Where(Data(x), v.Filter), v.Index);
        int count;
        if (v.Trace != 0 || E.TryGetNonEnumeratedCount(q, out count)) return -1;
        GC.Collect();
        return unchecked(Fold(E.ToArray(q)) * 9 + Fold(E.ToArray(q)) + v.Trace);
    }

    public static int Prefix(int x)
    {
        var v = new Visitor();
        var a = Data(x);
        var head = E.TakeWhile(a, v.Before);
        var tail = E.SkipWhile(a, v.Before);
        if (v.Trace != 0) return -1;
        return unchecked(Fold(E.ToArray(head)) + Fold(E.ToArray(tail)) * 17 + v.Trace);
    }

    public static int Paired(int x)
    {
        var v = new Visitor();
        var a = Data(x);
        var q = E.Zip(E.Select(a, v.Key), E.Range(2, 2), v.Index);
        if (v.Trace != 0) return -1;
        a[0] = x;
        GC.Collect();
        return unchecked(Fold(E.ToArray(q)) * 23 + v.Trace);
    }

    public static int Lazy(int x)
    {
        var v = new Visitor();
        var q = E.UnionBy(E.Repeat(x, 1), E.Select(Data(x), v.Fail), v.Key);
        int first = E.First(q);
        return unchecked(first * 5 + v.Trace);
    }

    public static int Throwing(int x)
    {
        var v = new Visitor();
        var q = E.DistinctBy(Data(x), v.Fail);
        int first = E.First(q);
        try { return Fold(E.ToArray(q)); }
        catch (FormatException) { return unchecked(first * 17 + v.Trace + E.First(q)); }
    }

    public static int Nulls(int x)
    {
        int seen = 0;
        var v = new Visitor();
        try { E.ExceptBy<int, int>(Data(x), null, v.Key); }
        catch (ArgumentNullException) { seen |= 1; }
        try { E.DistinctBy<int, int>(Data(x), null); }
        catch (ArgumentNullException) { seen |= 2; }
        try { E.Zip<int, int, int>(Data(x), Data(x), (Func<int, int, int>)null); }
        catch (ArgumentNullException) { seen |= 4; }
        return x ^ seen;
    }
}
