using System;
using System.Collections.Generic;

public static class List17Cases
{
    public static int Capacity(int x)
    {
        var a = new List<int>();
        int initial = a.Capacity;
        for (int i = 0; i < 5; i++) a.Add(i + x);
        int grown = a.Capacity;
        int ensured = a.EnsureCapacity(10);
        a.Capacity = 12;
        a.TrimExcess();
        int trimmed = a.Capacity;
        a.Clear();
        return initial + 3 * grown + 5 * ensured + 7 * trimmed + 11 * a.Capacity + 13 * a.Count;
    }

    public static int Editing(int x)
    {
        var a = new List<int>(2);
        a.Add(13);
        a.Insert(0, x);
        a.Insert(2, 7);
        a[1] = 29;
        int flags = a.Contains(7) ? 1 : 0;
        if (a.Remove(7)) flags |= 2;
        if (!a.Remove(13)) flags |= 4;
        a.RemoveAt(0);
        return unchecked(31 * flags + a.Count + 5 * a[0] + a.Capacity);
    }

    public static int Ranges(int x)
    {
        int[] source = new int[3];
        source[0] = x;
        source[1] = 17;
        source[2] = ~x;
        var a = new List<int>(source);
        a.InsertRange(1, a);
        a.AddRange(source);
        var b = new List<int>(a);
        b.AddRange(b);
        a.RemoveRange(2, 2);
        a.InsertRange(2, source);
        var c = a.GetRange(1, 4);
        var d = b.Slice(3, 5);
        c[0] = 19;
        return unchecked(a[1] + b[13] + c[0] + d[2] + 11 * a.Count + 23 * b.Capacity + 37 * d.Capacity);
    }

    public static int Search(int x)
    {
        var a = new List<int>();
        a.Add(4);
        a.Add(x);
        a.Add(4);
        a.Add(7);
        a.Add(x);
        int first = a.IndexOf(x) + 7 * a.IndexOf(x, 2) + 11 * a.IndexOf(x, 2, 2);
        int last = a.LastIndexOf(x) + 13 * a.LastIndexOf(x, 2) + 17 * a.LastIndexOf(x, 3, 2);
        return first + last * 19;
    }

    public static int Ordered(int x)
    {
        var a = new List<int>();
        a.Add(8);
        a.Add(-10);
        a.Add(x);
        a.Add(2);
        a.Reverse();
        a.Reverse(1, 3);
        int result = a[1];
        a.Sort(1, 3, null);
        result ^= a[2];
        a.Sort((IComparer<int>)null);
        result ^= a[0];
        a.Sort();
        return unchecked(result + 5 * a.BinarySearch(x) + 11 * a.BinarySearch(5, null) +
                         13 * a.BinarySearch(1, 2, 8, null));
    }

    public static int Copying(int x)
    {
        var a = new List<int>();
        a.Add(5);
        a.Add(x);
        a.Add(11);
        var b = a.ToArray();
        var c = new int[8];
        a.CopyTo(c);
        a.CopyTo(c, 4);
        a.CopyTo(1, c, 2, 2);
        a.Clear();
        int same = a.ToArray() == a.ToArray() ? 7 : 0;
        GC.Collect();
        return unchecked(same + b[0] + b[1] * 3 + c[1] * 5 + c[2] * 7 + c[5] * 11 + c[6]);
    }

    public static int Enumerating(int x)
    {
        var a = new List<int>();
        a.Add(x);
        a.Add(7);
        var it = a.GetEnumerator();
        int sum = it.Current;
        if (it.MoveNext()) sum += it.Current;
        var copy = it;
        if (it.MoveNext()) sum += 3 * it.Current;
        sum += 5 * copy.Current;
        if (!it.MoveNext()) sum += it.Current;
        it.Dispose();
        foreach (int v in a) sum = unchecked(sum * 17 + v);
        return sum;
    }

    public static int Invalidated(int x)
    {
        var a = new List<int>();
        a.Add(x);
        var e = a.GetEnumerator();
        a.EnsureCapacity(20);
        int mask = e.MoveNext() ? 1 : 0;
        a[0] = x;
        try { e.MoveNext(); }
        catch (InvalidOperationException) { mask |= 2; }
        e = a.GetEnumerator();
        a.RemoveRange(0, 0);
        if (e.MoveNext()) mask |= 4;
        a.Clear();
        try { e.MoveNext(); }
        catch (InvalidOperationException) { mask |= 8; }
        return mask ^ x;
    }

    public static int Bounds(int x)
    {
        int mask = 0;
        try { new List<int>(-1); }
        catch (ArgumentOutOfRangeException) { mask |= 1; }
        var a = new List<int>();
        a.Add(x);
        try { a.Capacity = 0; }
        catch (ArgumentOutOfRangeException) { mask |= 2; }
        try { a.RemoveAt(-1); }
        catch (ArgumentOutOfRangeException) { mask |= 4; }
        try { a.Insert(2, x); }
        catch (ArgumentOutOfRangeException) { mask |= 8; }
        try { mask += a[1]; }
        catch (ArgumentOutOfRangeException) { mask |= 16; }
        try { a.GetRange(1, 1); }
        catch (ArgumentException) { mask |= 32; }
        try { a.CopyTo(new int[0]); }
        catch (ArgumentException) { mask |= 64; }
        try { a.AddRange(null); }
        catch (ArgumentNullException) { mask |= 128; }
        int value = a[0];
        a.Clear();
        if (a.LastIndexOf(x, 0, -1) == -1) mask |= 256;
        try { mask += a.LastIndexOf(x, 0); }
        catch (ArgumentOutOfRangeException) { mask |= 512; }
        return mask ^ value;
    }
}
