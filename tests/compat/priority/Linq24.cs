#nullable disable
using System;
using E = System.Linq.Enumerable;

public static class Linq24Cases
{
    private sealed class Visitor
    {
        public int Trace;
        public int Outer(int a)
        {
            Trace = unchecked(Trace * 29 + a);
            return a & 3;
        }
        public int Inner(int b)
        {
            Trace = unchecked(Trace * 41 + b);
            return b & 3;
        }
        public int Pair(int a, int b)
        {
            Trace = unchecked(Trace * 53 + a - b);
            return unchecked(a * 71 + b);
        }
        public int Fail(int a)
        {
            if (a == 5) throw new FormatException();
            return Outer(a);
        }
    }

    private static int[] Data(int x)
    {
        var a = new int[4];
        a[0] = 1;
        a[1] = 5;
        a[2] = x;
        a[3] = 2;
        return a;
    }

    private static int Fold(int[] a)
    {
        int h = a.Length;
        for (int i = 0; i < a.Length; ++i) h = unchecked(h * 37 + a[i]);
        return h;
    }

    public static int Matches(int x)
    {
        var v = new Visitor();
        var a = Data(x);
        var b = Data(3);
        var q = E.Join(a, b, v.Outer, v.Inner, v.Pair);
        if (v.Trace != 0 || E.TryGetNonEnumeratedCount(q, out int count) || count != 0) return -1;
        int h = Fold(E.ToArray(q));
        b[0] = x;
        a[3] = 7;
        GC.Collect();
        return unchecked(h * 11 + Fold(E.ToArray(q)) + v.Trace);
    }

    public static int Left(int x)
    {
        var v = new Visitor();
        var q = E.LeftJoin(Data(x), E.Range(3, 3), v.Outer, v.Inner, v.Pair);
        GC.Collect();
        return unchecked(Fold(E.ToArray(q)) + v.Trace);
    }

    public static int Right(int x)
    {
        var v = new Visitor();
        var q = E.RightJoin(E.Range(3, 3), Data(x), v.Outer, v.Inner, v.Pair);
        GC.Collect();
        return unchecked(Fold(E.ToArray(q)) + v.Trace);
    }

    public static int Comparers(int x)
    {
        var v = new Visitor();
        var a = Data(x);
        var b = E.Repeat(5, 2);
        int j = Fold(E.ToArray(E.Join(a, b, v.Outer, v.Inner, v.Pair, null)));
        int l = Fold(E.ToArray(E.LeftJoin(a, b, v.Outer, v.Inner, v.Pair, null)));
        int r = Fold(E.ToArray(E.RightJoin(b, a, v.Outer, v.Inner, v.Pair, null)));
        return unchecked(j * 37 + l * 7 + r + v.Trace);
    }

    public static int Lazy(int x)
    {
        var v = new Visitor();
        var q = E.Join(Data(x), Data(3), v.Fail, v.Inner, v.Pair);
        int first = E.First(q);
        try { return Fold(E.ToArray(q)); }
        catch (FormatException) { return unchecked(first * 17 + v.Trace + x); }
    }

    public static int Empty(int x)
    {
        var v = new Visitor();
        var a = Data(x);
        var b = E.Empty<int>();
        int h = E.Count(E.Join(a, b, v.Fail, v.Inner, v.Pair));
        h += E.Count(E.RightJoin(a, b, v.Fail, v.Inner, v.Pair));
        h += Fold(E.ToArray(E.LeftJoin(a, b, v.Outer, v.Inner, v.Pair)));
        return unchecked(h + v.Trace);
    }

    public static int Nulls(int x)
    {
        int seen = 0;
        var a = Data(x);
        var v = new Visitor();
        try { E.Join<int, int, int, int>(a, null, v.Outer, v.Inner, v.Pair); }
        catch (ArgumentNullException) { seen |= 1; }
        try { E.LeftJoin<int, int, int, int>(a, a, null, v.Inner, v.Pair); }
        catch (ArgumentNullException) { seen |= 2; }
        try { E.RightJoin<int, int, int, int>(a, a, v.Outer, null, v.Pair); }
        catch (ArgumentNullException) { seen |= 4; }
        try { E.Join<int, int, int, int>(a, a, v.Outer, v.Inner, null); }
        catch (ArgumentNullException) { seen |= 8; }
        return seen ^ x;
    }

    public static int Bounded(int x)
    {
        var q = E.Sequence(-5, 7, 3);
        if (E.TryGetNonEnumeratedCount(q, out int count) || count != 0) return -1;
        int a = Fold(E.ToArray(q));
        int b = Fold(E.ToArray(E.Sequence(8, -4, -5)));
        int c = Fold(E.ToArray(E.Sequence(int.MinValue, int.MaxValue, int.MaxValue)));
        return unchecked(a * 17 + b * 19 + c + E.ElementAt(q, x & 3));
    }

    public static int Repeated(int x)
    {
        var q = E.Sequence(x, x, 0);
        if (!E.TryGetNonEnumeratedCount(q, out int count) || count != 1) return -1;
        return unchecked(E.Single(q) * 5 + E.Single(E.Sequence(int.MaxValue - 1, int.MaxValue, 3))
            + E.Single(E.Sequence(int.MinValue + 1, int.MinValue, -2)));
    }

    public static int Infinite(int x)
    {
        var q = E.InfiniteSequence(x, int.MaxValue);
        if (E.TryGetNonEnumeratedCount(q, out int count) || count != 0) return -1;
        int a = Fold(E.ToArray(E.Take(q, 7)));
        int b = Fold(E.ToArray(E.Take(E.InfiniteSequence(x, 0), 5)));
        int c = Fold(E.ToArray(E.Take(E.InfiniteSequence(x, -2), 4)));
        return unchecked(a * 7 + b * 11 + c + E.First(q));
    }

    public static int WrongStep(int x)
    {
        int seen = 0;
        try { E.Sequence(1, 5, -1); }
        catch (ArgumentOutOfRangeException) { seen |= 1; }
        try { E.Sequence(5, 1, 1); }
        catch (ArgumentOutOfRangeException) { seen |= 2; }
        try { E.Sequence(1, 5, 0); }
        catch (ArgumentOutOfRangeException) { seen |= 4; }
        return seen ^ x;
    }
}
