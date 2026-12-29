using System;
using System.Collections.Generic;

public static class Collections29Cases
{
    public static int CompareSigned(int x)
    {
        int a = Comparer<int>.Default.Compare(x, int.MinValue);
        int b = Comparer<int>.Default.Compare(x, int.MaxValue);
        int c = Comparer<int>.Default.Compare(x, x);
        return 31 * a + 7 * b + c;
    }

    public static int CompareHash(int x)
    {
        int h = EqualityComparer<int>.Default.GetHashCode(x);
        if (EqualityComparer<int>.Default.Equals(x, x)) h ^= 93;
        if (EqualityComparer<int>.Default.Equals(x, 0)) h ^= 173;
        return h;
    }

    public static int SortedDefault(int x)
    {
        var values = new SortedSet<int>(Comparer<int>.Default) { x, 0, -1, x };
        var copy = new SortedSet<int>(values, values.Comparer);
        values.Clear();
        GC.Collect();
        int order = copy.Comparer.Compare(copy.Min, copy.Max);
        return unchecked(copy.Min * 17 + copy.Max + order * 11 + copy.Count);
    }

    public static int SortedNull(int x)
    {
        var a = new SortedSet<int>((IComparer<int>)null) { x };
        var b = new SortedSet<int>(new[] { x, -7, 7, x }, null);
        return a.Comparer.Compare(x, 0) + 17 * b.Comparer.Compare(b.Min, x) + b.Count;
    }

    public static int HashDefault(int x)
    {
        var source = new HashSet<int>(EqualityComparer<int>.Default) { x, 0, 2, x };
        var copy = new HashSet<int>(source, source.Comparer);
        source.Clear();
        GC.Collect();
        int h = copy.Comparer.GetHashCode(x);
        if (copy.Comparer.Equals(x, 0)) h ^= 313;
        return unchecked(31 * h + copy.Count + (copy.Contains(x) ? 11 : 0));
    }

    public static int HashCapacity(int x)
    {
        var a = new HashSet<int>(5, EqualityComparer<int>.Default) { x, 7, 7 };
        var b = new HashSet<int>(new[] { x, x, 0 }, null);
        var c = new HashSet<int>((IEqualityComparer<int>)null) { x };
        return unchecked(a.Capacity * 31 + a.Count + b.Count * 13 + c.Comparer.GetHashCode(x));
    }

    public static int SetExceptions(int x)
    {
        int h = x;
        try { _ = new HashSet<int>(-1, EqualityComparer<int>.Default); }
        catch (ArgumentOutOfRangeException) { h ^= 11; }
        try { _ = new SortedSet<int>(null, Comparer<int>.Default); }
        catch (ArgumentNullException) { h ^= 37; }
        try { _ = new HashSet<int>(null, EqualityComparer<int>.Default); }
        catch (ArgumentNullException) { h ^= 83; }
        return h;
    }

    public static int ListOrdering(int x)
    {
        var a = new List<int> { x, -3, 3, 0 };
        a.Sort(Comparer<int>.Default);
        int h = a.BinarySearch(x, Comparer<int>.Default);
        a.Reverse();
        a.Sort(1, 3, Comparer<int>.Default);
        return unchecked(h * 17 + a[0] + a.BinarySearch(1, 3, x, Comparer<int>.Default));
    }
}

