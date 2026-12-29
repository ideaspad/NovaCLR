#nullable disable
using System;
using System.Collections.Generic;
using E = System.Linq.Enumerable;

public static class Linq19Cases
{
    private sealed class Probe
    {
        public int Key;
        public int Calls;
        public int Trace;

        public bool Match(int n)
        {
            ++Calls;
            Trace = unchecked(Trace * 11 + n);
            return n == Key;
        }

        public bool ThrowAt(int n)
        {
            if (n == Key) throw new FormatException();
            return false;
        }

        public int Score(int n)
        {
            ++Calls;
            return n & 7;
        }

        public int Fold(int a, int b)
        {
            ++Calls;
            return unchecked(a * 13 + b);
        }
    }

    private static int[] Data(int x)
    {
        int[] a = new int[5];
        a[0] = 11;
        a[1] = x;
        a[2] = 53;
        a[3] = x;
        a[4] = -17;
        return a;
    }

    public static int Sequence(int x)
    {
        var list = new List<int>(Data(x));
        IEnumerable<int> q = x < 0 ? list : Data(~x);
        if (!E.TryGetNonEnumeratedCount(q, out int size)) return -1;
        int flags = E.Any(q) ? 1 : 0;
        if (E.Contains(q, x)) flags |= 2;
        if (E.Contains(q, 53, null)) flags |= 4;
        return unchecked(size + 3 * E.Count(q) + 7 * (int)E.LongCount(q) + 11 * flags +
                         13 * E.First(q) + 17 * E.Last(q) + E.ElementAt(q, 1));
    }

    public static int Defaults(int x)
    {
        var empty = new List<int>();
        var one = new List<int>();
        one.Add(x);
        int flags = E.Any(empty) ? 1 : 0;
        return unchecked(flags + E.FirstOrDefault(empty) + E.LastOrDefault(empty) + E.SingleOrDefault(empty) +
            3 * E.FirstOrDefault(empty, 17) + 7 * E.LastOrDefault(empty, -21) + 11 * E.SingleOrDefault(empty, x) +
            13 * E.Single(one) + 17 * E.ElementAtOrDefault(one, -1));
    }

    public static int Index(int x)
    {
        var a = new List<int>(Data(x));
        int result = E.ElementAt(a, ^2);
        result ^= E.ElementAtOrDefault(a, ^0);
        result ^= E.ElementAtOrDefault(a, ^6);
        try { result += E.ElementAt(a, ^0); }
        catch (ArgumentOutOfRangeException) { result ^= 31; }
        return result;
    }

    public static int Numeric(int x)
    {
        var q = new List<int>(Data(x & 127));
        int sum = E.Sum(q);
        return sum + 3 * E.Min(q) + 5 * E.Max(q) + 7 * E.Min<int>(q) + 13 * E.Max<int>(q) +
               17 * (int)E.Average(q) + 19 * E.Min(q, (IComparer<int>)null) + 23 * E.Max(q, (IComparer<int>)null);
    }

    public static int Materialize(int x)
    {
        int[] data = Data(x);
        var list = E.ToList(data);
        var read = list.AsReadOnly();
        var copy = E.ToArray(read);
        var duplicate = E.ToList(Array.AsReadOnly(copy));
        int flags = E.SequenceEqual(list, copy) ? 1 : 0;
        list[0] = 71;
        if (!E.SequenceEqual(read, duplicate, null)) flags |= 2;
        if (E.SequenceEqual(duplicate, data, null)) flags |= 4;
        if (E.SequenceEqual(Array.AsReadOnly(copy), duplicate)) flags |= 8;
        return unchecked(flags + E.First(read) + 11 * copy[0] + 17 * E.ElementAt(duplicate, 3));
    }

    public static int Match(int x)
    {
        var q = new List<int>(Data(x));
        var p = new Probe { Key = x };
        Func<int, bool> match = p.Match;
        int first = E.First(q, match);
        int last = E.Last(q, match);
        int flags = E.Any(q, match) ? 1 : 0;
        if (!E.All(q, match)) flags |= 2;
        int count = E.Count(q, match);
        long length = E.LongCount(q, match);
        p.Key = 53;
        int single = E.Single(q, match);
        return unchecked(first + 5 * last + flags + 7 * count + 13 * (int)length + 17 * single + p.Trace);
    }

    public static int Fallback(int x)
    {
        var q = Data(x);
        var p = new Probe { Key = 83 };
        Func<int, bool> match = p.Match;
        int first = E.FirstOrDefault(q, match) + E.FirstOrDefault(q, match, x);
        int last = E.LastOrDefault(q, match) + E.LastOrDefault(q, match, -11);
        int single = E.SingleOrDefault(q, match) + E.SingleOrDefault(q, match, 19);
        return unchecked(first + 5 * last + 11 * single + 17 * p.Calls + p.Trace);
    }

    public static int Projections(int x)
    {
        var q = new List<int>(Data(x));
        var p = new Probe();
        Func<int, int> score = p.Score;
        return E.Sum(q, score) + 3 * (int)E.Average(q, score) + 7 * E.Min(q, score) + 11 * E.Max(q, score) +
               13 * E.Min<int, int>(q, score) + 17 * E.Max<int, int>(q, score) + 19 * p.Calls;
    }

    public static int ByKey(int x)
    {
        var q = Data(x);
        var p = new Probe();
        Func<int, int> score = p.Score;
        return unchecked(E.MinBy(q, score) + 11 * E.MaxBy(q, score) + 13 * E.MinBy(q, score, null) +
                         17 * E.MaxBy(q, score, null) + p.Calls);
    }

    public static int Fold(int x)
    {
        var q = new List<int>(Data(x));
        var p = new Probe();
        Func<int, int, int> fold = p.Fold;
        return unchecked(E.Aggregate(q, fold) + 3 * E.Aggregate(q, 7, fold) +
                         11 * E.Aggregate(q, -19, fold, p.Score) + p.Calls);
    }

    public static int Failures(int x)
    {
        var q = new List<int>(Data(x));
        var p = new Probe { Key = x };
        int flags = 0;
        try { E.Single(q, p.Match); }
        catch (InvalidOperationException) { flags |= 1; }
        try { E.Last(q, p.ThrowAt); }
        catch (FormatException) { flags |= 2; }
        p.Key = 41;
        try { E.First(q, p.Match); }
        catch (InvalidOperationException) { flags |= 4; }
        try { E.Any(q, null); }
        catch (ArgumentNullException) { flags |= 8; }
        try { E.Count<int>(null); }
        catch (ArgumentNullException) { flags |= 16; }
        try { E.SequenceEqual(q, null); }
        catch (ArgumentNullException) { flags |= 32; }
        try { E.ElementAt(q, -1); }
        catch (ArgumentOutOfRangeException) { flags |= 64; }
        return flags ^ x;
    }

    public static int EmptyAndOverflow(int x)
    {
        var q = new List<int>();
        int flags = 0;
        try { E.Min(q); }
        catch (InvalidOperationException) { flags |= 1; }
        try { E.First(q); }
        catch (InvalidOperationException) { flags |= 2; }
        try { E.Single(q); }
        catch (InvalidOperationException) { flags |= 4; }
        q.Add(int.MaxValue);
        q.Add(1);
        try { E.Sum(q); }
        catch (OverflowException) { flags |= 8; }
        try { E.SingleOrDefault(q, x); }
        catch (InvalidOperationException) { flags |= 16; }
        return flags ^ x;
    }
}
