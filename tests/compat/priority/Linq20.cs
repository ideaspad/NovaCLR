#nullable disable
using System;
using System.Collections.Generic;
using E = System.Linq.Enumerable;

public static class Linq20Cases
{
    private sealed class Visitor
    {
        public int Calls;
        public int Offset;
        public bool Even(int n)
        {
            ++Calls;
            return (n & 1) == 0;
        }
        public int Map(int n)
        {
            ++Calls;
            return unchecked(7 * n + Offset);
        }
        public bool Reject(int n)
        {
            ++Calls;
            if (n == 4) throw new FormatException();
            return true;
        }
    }

    private static int[] Data(int x)
    {
        int[] a = new int[5];
        a[0] = 2;
        a[1] = 3;
        a[2] = 4;
        a[3] = x;
        a[4] = 8;
        return a;
    }

    public static int Deferred(int x)
    {
        var v = new Visitor { Offset = x };
        var a = Data(x);
        var q = E.Select(E.Where(E.AsEnumerable(a), v.Even), v.Map);
        if (v.Calls != 0) return -10;
        a[0] = 10;
        int first = E.First(q);
        if (v.Calls != 2) return -20;
        a[0] = 1;
        v.Offset = 17;
        var result = E.ToArray(q);
        return unchecked(first + 3 * result[0] + 5 * result.Length + 11 * v.Calls);
    }

    public static int LiveList(int x)
    {
        var a = new List<int>(Data(x));
        var v = new Visitor { Offset = 5 };
        var q = E.Take(E.Skip(E.Select(a, v.Map), 1), 6);
        int flags = E.TryGetNonEnumeratedCount(q, out int n) ? n : -1;
        a.Add(6);
        int last = E.Last(q);
        a[1] = 27;
        var result = E.ToList(q);
        return unchecked(flags + 3 * result.Count + 11 * result[0] + 13 * last + 31 * v.Calls);
    }

    public static int Generators(int x)
    {
        int start = x & 15;
        var range = E.Range(start, 6);
        var tail = E.Skip(range, 3);
        var copies = E.Repeat(x, 3);
        int flags = E.Any(E.Empty<int>()) ? 1 : 0;
        if (E.TryGetNonEnumeratedCount(copies, out int n)) flags += n;
        if (!E.Any(E.Take(range, -1))) flags |= 8;
        return unchecked(flags + E.Sum(tail) + E.ElementAt(range, ^1) + E.Last(copies) + E.First(E.Skip(range, -3)));
    }

    public static int Sets(int x)
    {
        int[] a = Data(x);
        int[] b = Data(8);
        var union = E.Union(a, b);
        var both = E.Intersect(a, b, null);
        var minus = E.Except(a, b);
        var unique = E.Distinct(a, null);
        a[1] = 4;
        int flags = E.SequenceEqual(unique, E.Distinct(a)) ? 1 : 0;
        if (E.SequenceEqual(union, E.Union(a, b, null))) flags |= 2;
        if (E.SequenceEqual(both, E.Intersect(a, b))) flags |= 4;
        if (E.SequenceEqual(minus, E.Except(a, b, null))) flags |= 8;
        return unchecked(flags + E.Count(union) * 7 + E.Sum(both) * 11 + E.FirstOrDefault(minus) * 17);
    }

    public static int Tail(int x)
    {
        var v = new Visitor();
        var q = E.Where(Data(x), v.Even);
        int second = E.ElementAt(q, ^2);
        int first = E.ElementAt(q, 0);
        int missing = E.ElementAtOrDefault(q, ^20);
        int flags = E.TryGetNonEnumeratedCount(q, out int n) ? -1 : n;
        return unchecked(flags + first + 3 * second + 5 * missing + 7 * v.Calls);
    }

    public static int Materialize(int x)
    {
        var v = new Visitor();
        var a = new List<int>(E.Where(Data(x), v.Even));
        a.AddRange(E.Range(11, 3));
        a.InsertRange(1, E.Repeat(x, 2));
        return unchecked(a.Count + 3 * a[1] + 7 * a[3] + 11 * a[a.Count - 1] + 17 * v.Calls);
    }

    public static int Capacity(int x)
    {
        var a = new List<int>(E.Take(E.Repeat(x, 12), 5));
        var b = new List<int>(E.Skip(E.Range(2, 10), 5));
        var c = new List<int>(E.Skip(new int[7], 2));
        var d = new List<int>(E.Select(Data(x), new Visitor().Map));
        var e = new List<int>();
        e.AddRange(E.Range(0, 5));
        var f = new List<int>();
        f.InsertRange(0, E.Repeat(x, 5));
        return a.Capacity + 10 * b.Capacity + 100 * c.Capacity + 1000 * d.Capacity
            + 10000 * e.Capacity + 100000 * f.Capacity;
    }

    public static int FilterOrder(int x)
    {
        var v = new Visitor { Offset = x };
        int a = E.Last(E.Select(E.Where(E.Range(1, 4), v.Even), v.Map));
        int b = E.Last(E.Where(E.Repeat(2, 4), v.Even));
        int c = E.Last(E.Where(Data(x), v.Even));
        return unchecked(a + 7 * b + 11 * c + 17 * v.Calls);
    }

    public static int Roots(int x)
    {
        var q = E.Select(E.Where(Data(x), new Visitor().Even), new Visitor { Offset = 17 }.Map);
        GC.Collect();
        int first = E.First(q);
        GC.Collect();
        return unchecked(first + 7 * E.Last(q) + 13 * E.Count(q));
    }

    public static int Failures(int x)
    {
        var v = new Visitor();
        int flags = 0;
        try { E.Range(int.MaxValue, 2); }
        catch (ArgumentOutOfRangeException) { flags |= 1; }
        try { E.Repeat(x, -1); }
        catch (ArgumentOutOfRangeException) { flags |= 2; }
        try { E.Where<int>(null, v.Even); }
        catch (ArgumentNullException) { flags |= 4; }
        try { E.Select<int,int>(Data(x), (Func<int, int>)null); }
        catch (ArgumentNullException) { flags |= 8; }
        try { E.Union<int>(Data(x), null); }
        catch (ArgumentNullException) { flags |= 16; }
        var q = E.Where(Data(x), v.Reject);
        if (v.Calls == 0 && E.First(q) == 2) flags |= 32;
        try { E.ToArray(q); }
        catch (FormatException) { flags |= 64; }
        return flags ^ v.Calls ^ x;
    }
}
