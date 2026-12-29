#nullable disable
using System;
using System.Collections.Generic;
using System.Linq;
using E = System.Linq.Enumerable;

public static class Linq21Cases
{
    private sealed class Visitor
    {
        public int Calls;
        public int Trace;
        public int Group(int n)
        {
            Trace = unchecked(Trace * 3 + 1);
            return n & 1;
        }
        public int Rank(int n)
        {
            Trace = unchecked(Trace * 3 + 2);
            return n;
        }
        public int Key(int n)
        {
            ++Calls;
            return n & 3;
        }
        public bool Positive(int n)
        {
            ++Calls;
            return n > 0;
        }
        public bool Reject(int n)
        {
            ++Calls;
            if (n == 5) throw new FormatException();
            return true;
        }
    }

    private static int[] Data(int x)
    {
        var a = new int[5];
        a[0] = 7;
        a[1] = 3;
        a[2] = 0;
        a[3] = 5;
        a[4] = x;
        return a;
    }

    private static int Hash(int[] a)
    {
        int hash = a.Length;
        for (int i = 0; i < a.Length; ++i) hash = unchecked(hash * 31 + a[i]);
        return hash;
    }

    public static int Edges(int x)
    {
        var v = new Visitor();
        var q = E.Where(Data(x), v.Reject);
        var withHead = E.Prepend(q, x);
        var withTail = E.Append(q, 19);
        int n = E.First(withHead) + E.Last(withTail);
        if (!E.Contains(withTail, 19) || v.Calls != 0) return -100;
        int k = E.First(E.Concat(withHead, withTail));
        try { E.ToArray(withTail); }
        catch (FormatException) { return unchecked(k + 7 * n + 13 * v.Calls); }
        return -20;
    }

    public static int Concat(int x)
    {
        var a = Data(x);
        var b = new List<int>();
        var q = E.Concat(E.Prepend(a, 11), E.Append(b, 12));
        int before = E.TryGetNonEnumeratedCount(q, out int n) ? n : 0;
        b.Add(21);
        a[0] = x;
        int after = E.Count(q);
        var result = E.ToArray(q);
        return unchecked(before + after * 31 + Hash(result));
    }

    public static int Reversed(int x)
    {
        var a = Data(x);
        var q = E.Reverse(a);
        a[2] = 14;
        int hash = Hash(E.ToArray(q));
        var v = new Visitor();
        var b = E.Reverse(E.Select(a, v.Key));
        int first = E.First(b);
        int last = E.Last(b);
        return unchecked(hash + 3 * first + 7 * last + 11 * v.Calls);
    }

    public static int Fallback(int x)
    {
        var a = E.DefaultIfEmpty(E.Empty<int>());
        var b = E.DefaultIfEmpty(E.Where(Data(0), new Visitor().Positive), x);
        var c = E.DefaultIfEmpty(E.Take(b, 0), x);
        return unchecked(E.Single(a) + 3 * E.Count(b) + 7 * E.Last(b) + 13 * E.Single(c));
    }

    public static int Compare(int x)
    {
        var a = Data(x);
        IOrderedEnumerable<int> up = E.Order(a);
        IOrderedEnumerable<int> down = E.OrderDescending(a, null);
        a[0] = -13;
        bool same = E.SequenceEqual(up, E.Order(a, null)) && E.SequenceEqual(down, E.OrderDescending(a));
        if (!same) return -1;
        return unchecked(Hash(E.ToArray(up)) + 7 * Hash(E.ToArray(down)));
    }

    public static int Stable(int x)
    {
        var v = new Visitor();
        var a = Data(x);
        var up = E.OrderBy(a, v.Key);
        var down = E.OrderByDescending(a, v.Key, null);
        if (E.Count(up) != 5 || v.Calls != 0) return -1;
        a[2] = 11;
        if (!E.SequenceEqual(up, E.OrderBy(a, v.Key, null))) return -2;
        if (!E.SequenceEqual(down, E.OrderByDescending(a, v.Key))) return -3;
        int p = Hash(E.ToArray(up));
        int q = Hash(E.ToArray(down));
        return unchecked(p + 3 * q + 11 * v.Calls);
    }

    public static int SecondaryKeys(int x)
    {
        var v = new Visitor();
        var a = Data(x);
        var groups = E.OrderBy(a, v.Group);
        var up = E.ThenBy(groups, v.Rank);
        var down = E.ThenByDescending(groups, v.Rank, null);
        if (v.Trace != 0 || E.Count(up) != 5) return -1;
        a[1] = -3;
        int p = Hash(E.ToArray(up));
        int q = Hash(E.ToArray(down));
        int trace = v.Trace;
        if (!E.SequenceEqual(up, E.ThenBy(groups, v.Rank, null))) return -2;
        if (!E.SequenceEqual(down, E.ThenByDescending(groups, v.Rank))) return -3;
        return unchecked(p + 7 * q + 13 * trace);
    }

    public static int Tail(int x)
    {
        var a = Data(x);
        var v = new Visitor();
        var q = E.Where(a, v.Positive);
        var head = E.SkipLast(q, 2);
        var tail = E.TakeLast(q, 2);
        int n = E.FirstOrDefault(head);
        int hash = Hash(E.ToArray(tail));
        var b = E.TakeLast(E.Select(a, v.Key), 2);
        int last = E.First(b);
        return unchecked(n + hash * 3 + last * 7 + 13 * v.Calls);
    }

    public static int Predicate(int x)
    {
        var a = Data(x);
        var v = new Visitor();
        var left = E.TakeWhile(a, v.Positive);
        var right = E.SkipWhile(a, v.Positive);
        if (v.Calls != 0) return -1;
        int p = Hash(E.ToArray(left));
        a[1] = -7;
        int q = Hash(E.ToArray(right));
        return unchecked(p + q * 3 + 11 * v.Calls);
    }

    public static int Bounds(int x)
    {
        var a = Data(x);
        int flags = 0;
        if (!E.Any(E.TakeLast(a, int.MinValue))) flags |= 1;
        if (E.SequenceEqual(a, E.SkipLast(a, -1))) flags |= 2;
        if (!E.Any(E.SkipLast(a, int.MaxValue))) flags |= 4;
        if (E.SequenceEqual(a, E.TakeLast(a, int.MaxValue))) flags |= 8;
        try { E.Concat(a, null); }
        catch (ArgumentNullException) { flags |= 16; }
        try { E.OrderBy<int,int>(a, null); }
        catch (ArgumentNullException) { flags |= 32; }
        try { E.TakeWhile<int>(a, (Func<int, bool>)null); }
        catch (ArgumentNullException) { flags |= 64; }
        try { E.Reverse((int[])null); }
        catch (ArgumentNullException) { flags |= 128; }
        return flags ^ x;
    }

    public static int KeyEvaluation(int x)
    {
        var v = new Visitor();
        var one = E.OrderBy(E.Repeat(x, 1), v.Key);
        int sum = E.ToArray(one)[0];
        int flags = v.Calls;
        sum = unchecked(sum + E.First(one));
        flags = flags * 10 + v.Calls;
        sum = unchecked(sum + E.Last(one));
        flags = flags * 10 + v.Calls;
        sum = unchecked(sum + E.ToList(one)[0]);
        return unchecked(sum + 10 * flags + v.Calls);
    }

    public static int PartitionAccess(int x)
    {
        var v = new Visitor();
        var a = E.Select(Data(x), v.Key);
        int k = E.ElementAt(E.Concat(a, a), 6);
        k += E.ElementAt(E.DefaultIfEmpty(a), 2);
        k += E.ElementAt(E.Prepend(a, x), 3);
        var b = E.Where(E.Range(1, 4), v.Positive);
        k += E.Last(E.Concat(b, b));
        return k + 31 * v.Calls;
    }

    public static int Roots(int x)
    {
        var q = E.OrderBy(E.Concat(Data(x), E.Reverse(Data(7))), new Visitor().Key);
        GC.Collect();
        return Hash(E.ToArray(q));
    }
}
