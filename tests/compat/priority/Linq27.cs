#nullable disable
using System;
using System.Linq;
using E = System.Linq.Enumerable;

public static class Linq27Cases
{
    private static int[] Data(int x)
    {
        var a = new int[5];
        a[0] = 4;
        a[1] = x;
        a[2] = 6;
        a[3] = 9;
        a[4] = 12;
        return a;
    }

    private static int Fold(int[] a)
    {
        int h = a.Length;
        for (int i = 0; i < a.Length; i++) h = unchecked(h * 41 + a[i]);
        return h;
    }

    public static int CastArray(int x)
    {
        var a = Data(x);
        var q = E.Cast<int>(a);
        a[3] = x;
        return Fold(E.ToArray(q)) ^ E.Count(q);
    }

    public static int TypeFilter(int x)
    {
        var a = Data(x);
        var q = E.OfType<int>(E.Skip(a, 1));
        a[1] = ~x;
        return unchecked(Fold(E.ToArray(q)) + E.First(q));
    }

    public static int NullSources(int x)
    {
        int h = x;
        try { E.Cast<int>(null); }
        catch (ArgumentNullException) { h ^= 1; }
        try { E.OfType<int>(null); }
        catch (ArgumentNullException) { h ^= 2; }
        try { E.Take<int>(null, 3..1); }
        catch (ArgumentNullException) { h ^= 4; }
        return h;
    }

    public static int Bounds(int x)
    {
        var a = Data(x);
        int h = Fold(E.ToArray(E.Take(a, 1..4)));
        h ^= Fold(E.ToArray(E.Take(a, ^4..^1)));
        h ^= Fold(E.ToArray(E.Take(a, ^3..4)));
        h ^= Fold(E.ToArray(E.Take(a, 1..^2)));
        h ^= Fold(E.ToArray(E.Take(a, ^20..30)));
        return h;
    }

    public static int Empty(int x)
    {
        var a = Data(x);
        return E.Count(E.Take(a, ^0..3)) + E.Count(E.Take(a, ^1..^2)) +
            E.Count(E.Take(a, 4..2)) + E.Count(E.Take(a, 3..^3)) + E.Count(E.Take(a, ^2..1));
    }

    private sealed class Visitor
    {
        public int Calls;
        public bool Accept(int n) { Calls++; return (n & 1) == 0; }
    }

    public static int Delayed(int x)
    {
        var a = Data(x);
        var v = new Visitor();
        var source = E.Where(a, v.Accept);
        var q = E.Take(source, ^3..3);
        if (v.Calls != 0 || E.TryGetNonEnumeratedCount(q, out int count)) return -1;
        var h = Fold(E.ToArray(q));
        a[0] = 5;
        a[1] = ~x;
        GC.Collect();
        return unchecked(h * 13 + Fold(E.ToArray(q)) + v.Calls);
    }

    public static int DeferredEnds(int x)
    {
        var a = Data(x);
        var v = new Visitor();
        var source = E.Where(a, v.Accept);
        int h = Fold(E.ToArray(E.Take(source, ^5..^1)));
        h ^= Fold(E.ToArray(E.Take(source, 1..^1)));
        h ^= Fold(E.ToArray(E.Take(source, ^2..)));
        return unchecked(h + v.Calls);
    }

    public static int RangeCounts(int x)
    {
        var a = Data(x);
        int h = E.TryGetNonEnumeratedCount(E.Take(a, 1..10), out int n) ? n : -1;
        if (E.TryGetNonEnumeratedCount(E.Take(a, ^3..^1), out n)) h += 100 + n;
        if (E.TryGetNonEnumeratedCount(E.Take(a, 1..^0), out n)) h += 200 + n;
        return h ^ x;
    }
}
