#nullable disable
using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;

public static class Collections26Cases
{
    private static int HashFold(HashSet<int> s)
    {
        int[] a = new int[s.Count];
        s.CopyTo(a);
        int h = s.Capacity;
        for (int i = 0; i < a.Length; ++i) h = unchecked(h * 31 + a[i]);
        return h;
    }

    public static int HashSelfSlots(int x)
    {
        var s = new HashSet<int>();
        s.Add(2);
        s.Add(3);
        s.Add(4);
        s.SymmetricExceptWith(s);
        s.Add(7);
        s.Add(x);
        return HashFold(s);
    }

    public static int HashSymmetricSlots(int x)
    {
        var a = new HashSet<int>();
        var b = new HashSet<int>();
        a.Add(3);
        a.Add(4);
        a.Add(5);
        b.Add(4);
        b.Add(x);
        a.SymmetricExceptWith(b);
        return HashFold(a);
    }

    public static int HashCopySlots(int x)
    {
        var a = new HashSet<int>();
        a.Add(3);
        a.Add(4);
        a.Add(5);
        a.Remove(4);
        var b = new HashSet<int>(a);
        b.Add(x);
        return HashFold(b);
    }

    private static int[] Data(int x)
    {
        var a = new int[4];
        a[0] = x;
        a[1] = -7;
        a[2] = 5;
        a[3] = x;
        return a;
    }

    private static int Fold(int[] a)
    {
        int h = a.Length;
        for (int i = 0; i < a.Length; ++i) h = unchecked(h * 31 + a[i]);
        return h;
    }

    public static int HashSlots(int x)
    {
        var s = new HashSet<int>(4);
        s.Add(x);
        s.Add(3);
        s.Add(6);
        s.Add(9);
        s.Remove(3);
        s.Remove(6);
        s.Add(12);
        s.Add(15);
        int[] a = new int[6];
        s.CopyTo(a, 1);
        bool present = s.Contains(x) && !s.Add(x);
        bool absent = !s.Remove(18);
        GC.Collect();
        return unchecked(Fold(a) + s.Count + (present ? 11 : 0) + (absent ? 29 : 0));
    }

    public static int HashGrowth(int x)
    {
        var s = new HashSet<int>();
        int h = s.EnsureCapacity(0);
        for (int i = 0; i < 18; ++i)
        {
            s.Add(unchecked(x + i));
            h = unchecked(h * 13 + s.Capacity);
        }
        h = unchecked(h * 17 + s.EnsureCapacity(87));
        s.TrimExcess(27);
        h = unchecked(h * 17 + s.Capacity);
        s.TrimExcess();
        h = unchecked(h * 17 + s.Capacity);
        s.Clear();
        return unchecked(h + 23 * s.Capacity + s.Count);
    }

    public static int HashTry(int x)
    {
        var s = new HashSet<int>(Data(x));
        bool yes = s.TryGetValue(x, out int found);
        bool no = s.TryGetValue(42, out int missing);
        int[] a = new int[5];
        s.CopyTo(a, 2, 2);
        return unchecked(Fold(a) + found + missing + (yes ? 13 : 0) + (no ? 17 : 0));
    }

    public static int HashRelations(int x)
    {
        var s = new HashSet<int>(Data(x));
        int[] a = Data(5);
        int h = s.IsSubsetOf(a) ? 1 : 0;
        if (s.IsSupersetOf(a)) h += 2;
        if (s.IsProperSubsetOf(a)) h += 4;
        if (s.IsProperSupersetOf(a)) h += 8;
        if (s.Overlaps(a)) h += 16;
        if (s.SetEquals(Data(x))) h += 32;
        return h;
    }

    public static int HashMutate(int x)
    {
        var s = new HashSet<int>();
        s.UnionWith(Data(x));
        s.SymmetricExceptWith(Data(3));
        int[] a = new int[2];
        s.CopyTo(a);
        s.IntersectWith(Data(x));
        bool keep = s.Contains(x);
        s.ExceptWith(Data(x));
        return unchecked(Fold(a) + (keep ? 11 : 0) + s.Count);
    }

    public static int HashAliasing(int x)
    {
        var s = new HashSet<int>(Data(x));
        s.IntersectWith(s);
        s.UnionWith(s);
        int n = s.Count;
        s.SymmetricExceptWith(s);
        return n * 17 + s.Count;
    }

    public static int SortedRange(int x)
    {
        var s = new SortedSet<int>();
        int h = s.Min + s.Max;
        s.Add(5);
        s.Add(x);
        s.Add(-7);
        if (!s.Add(x)) h += 7;
        int[] a = new int[3];
        s.CopyTo(a);
        h = unchecked(h + Fold(a) + 13 * s.Min + s.Max);
        if (s.Remove(x) && !s.Contains(x)) h += 11;
        s.Clear();
        return unchecked(h + s.Count + s.Max + s.Min);
    }

    public static int SortedTry(int x)
    {
        var s = new SortedSet<int>(Data(x));
        int[] a = new int[5];
        s.CopyTo(a, 1);
        int[] b = new int[4];
        s.CopyTo(b, 2, 2);
        bool yes = s.TryGetValue(x, out int found);
        bool no = s.TryGetValue(42, out int missing);
        return unchecked(Fold(a) + Fold(b) + found + missing + (yes ? 13 : 0) + (no ? 17 : 0));
    }

    public static int SortedRelations(int x)
    {
        var s = new SortedSet<int>(Data(5));
        int[] a = Data(x);
        int h = s.IsSubsetOf(a) ? 1 : 0;
        if (s.IsSupersetOf(a)) h += 2;
        if (s.IsProperSubsetOf(a)) h += 4;
        if (s.IsProperSupersetOf(a)) h += 8;
        if (s.Overlaps(a)) h += 16;
        if (s.SetEquals(Data(5))) h += 32;
        return h;
    }

    public static int SortedMutate(int x)
    {
        var s = new SortedSet<int>();
        s.UnionWith(Data(x));
        s.SymmetricExceptWith(Data(3));
        int[] a = new int[2];
        s.CopyTo(a);
        s.IntersectWith(Data(x));
        bool keep = s.Contains(x);
        s.ExceptWith(Data(x));
        return unchecked(Fold(a) + (keep ? 11 : 0) + s.Count);
    }

    public static int SetCopyErrors(int x)
    {
        var a = new SortedSet<int>(Data(x));
        var b = new HashSet<int>(Data(x));
        int h = 0;
        try { a.CopyTo(null); }
        catch (ArgumentNullException) { h += 1; }
        try { a.CopyTo(new int[2], -1); }
        catch (ArgumentOutOfRangeException) { h += 2; }
        try { b.CopyTo(new int[2]); }
        catch (ArgumentException) { h += 4; }
        try { b.CopyTo(new int[3], 0, -1); }
        catch (ArgumentOutOfRangeException) { h += 8; }
        return h;
    }

    public static int HashErrors(int x)
    {
        int h = 0;
        var s = new HashSet<int>(Data(x));
        try { s.EnsureCapacity(-1); }
        catch (ArgumentOutOfRangeException) { h += 1; }
        try { s.TrimExcess(2); }
        catch (ArgumentOutOfRangeException) { h += 2; }
        try { s.UnionWith(null); }
        catch (ArgumentNullException) { h += 4; }
        return h * 17 + s.Count;
    }

    public static int CollectionItems(int x)
    {
        var c = new Collection<int>();
        c.Add(7);
        c.Add(-3);
        c.Insert(1, x);
        c[2] = 17;
        var a = new int[5];
        c.CopyTo(a, 1);
        int h = unchecked(Fold(a) + c.IndexOf(x) + c[1]);
        if (c.Contains(17) && c.Remove(17)) h += 13;
        c.RemoveAt(0);
        h = unchecked(h * 13 + c.Count + c[0]);
        c.Clear();
        return unchecked(h + c.Count);
    }

    public static int CollectionErrors(int x)
    {
        var c = new Collection<int>();
        c.Add(x);
        int h = 0;
        try { c.Insert(2, 1); }
        catch (ArgumentOutOfRangeException) { h += 1; }
        try { c.RemoveAt(-1); }
        catch (ArgumentOutOfRangeException) { h += 2; }
        try { c[1] = 3; }
        catch (ArgumentOutOfRangeException) { h += 4; }
        return unchecked(h * 13 + c[0]);
    }

    public static int CrossSequence(int x)
    {
        var c = new Collection<int>();
        c.Add(5);
        c.Add(x);
        c.Add(x);
        var s = new SortedSet<int>(c);
        var h = new HashSet<int>(s);
        var q = new Queue<int>(h);
        return unchecked(31 * q.Dequeue() + q.Dequeue() + 17 * q.Capacity + (h.SetEquals(c) ? 1 : 0));
    }
}
