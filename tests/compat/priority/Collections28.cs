#nullable disable
using System;
using System.Collections.Generic;

public static class Collections28Cases
{
    private static int[] Data(int x)
    {
        var a = new int[4];
        a[0] = 3;
        a[1] = x;
        a[2] = -5;
        a[3] = 9;
        return a;
    }

    public static int StackCopy(int x)
    {
        var s = new Stack<int>(Data(x));
        var e = s.GetEnumerator();
        int h = e.Current;
        e.MoveNext();
        var other = e;
        s.EnsureCapacity(29);
        h += e.Current;
        while (e.MoveNext()) h = unchecked(h * 13 + e.Current);
        h = unchecked(h * 7 + e.Current);
        other.MoveNext();
        other.Dispose();
        h = unchecked(h * 31 + other.Current);
        if (other.MoveNext()) h += 101;
        return unchecked(h * 17 + other.Current);
    }

    public static int QueueWrap(int x)
    {
        var q = new Queue<int>(Data(x));
        q.Dequeue();
        q.Enqueue(11);
        var e = q.GetEnumerator();
        int h = e.Current;
        e.MoveNext();
        var copy = e;
        while (e.MoveNext()) h = unchecked(h * 13 + e.Current);
        copy.MoveNext();
        h = unchecked(h * 31 + copy.Current);
        copy.Dispose();
        return unchecked(h + e.Current + copy.Current + (copy.MoveNext() ? 91 : 0));
    }

    public static int SortedCopy(int x)
    {
        var set = new SortedSet<int>(Data(x));
        var e = set.GetEnumerator();
        e.MoveNext();
        int h = e.Current;
        var copy = e;
        e.MoveNext();
        copy.MoveNext();
        h = unchecked(h * 17 + e.Current + copy.Current * 5);
        e.Dispose();
        while (e.MoveNext()) h = unchecked(h * 13 + e.Current);
        return unchecked(h * 17 + e.Current + copy.Current);
    }

    public static int HashHoles(int x)
    {
        var set = new HashSet<int>(Data(x));
        var e = set.GetEnumerator();
        e.MoveNext();
        int h = e.Current;
        var copy = e;
        set.Remove(3);
        set.Remove(-5);
        set.EnsureCapacity(32);
        copy.Dispose();
        while (e.MoveNext()) h = unchecked(h * 13 + e.Current);
        while (copy.MoveNext()) h = unchecked(h * 7 + copy.Current);
        return unchecked(h + e.Current + copy.Current);
    }

    public static int Foreach(int x)
    {
        var a = Data(x);
        int h = 0;
        foreach (int n in new Queue<int>(a)) h = unchecked(h * 7 + n);
        foreach (int n in new Stack<int>(a)) h = unchecked(h * 11 + n);
        foreach (int n in new SortedSet<int>(a)) h = unchecked(h * 13 + n);
        foreach (int n in new HashSet<int>(a)) h = unchecked(h * 17 + n);
        return h;
    }

    public static int FailFast(int x)
    {
        var a = Data(x);
        var q = new Queue<int>(a);
        var s = new Stack<int>(a);
        var h = new HashSet<int>(a);
        var t = new SortedSet<int>(a);
        var qe = q.GetEnumerator();
        var se = s.GetEnumerator();
        var he = h.GetEnumerator();
        var te = t.GetEnumerator();
        q.EnsureCapacity(32);
        s.Pop();
        h.Add(23);
        t.Add(x);
        int errors = 0;
        try { qe.MoveNext(); }
        catch (InvalidOperationException) { errors += 1; }
        try { se.MoveNext(); }
        catch (InvalidOperationException) { errors += 2; }
        try { he.MoveNext(); }
        catch (InvalidOperationException) { errors += 4; }
        try { te.MoveNext(); }
        catch (InvalidOperationException) { errors += 8; }
        return errors;
    }
}
