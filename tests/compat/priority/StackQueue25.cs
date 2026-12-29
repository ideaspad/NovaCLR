#nullable disable
using System;
using System.Collections.Generic;
using E = System.Linq.Enumerable;

public static class StackQueue25Cases
{
    private static int[] Data(int x)
    {
        var values = new int[3];
        values[0] = 4;
        values[1] = x;
        values[2] = -7;
        return values;
    }

    private static int Fold(int[] values)
    {
        int h = values.Length;
        for (int i = 0; i < values.Length; ++i) h = unchecked(h * 31 + values[i]);
        return h;
    }

    public static int StackOrder(int x)
    {
        var a = Data(x);
        var s = new Stack<int>(a);
        a[1] = 11;
        s.Push(6);
        int n = s.Pop();
        GC.Collect();
        int[] copy = new int[5];
        s.CopyTo(copy, 1);
        int h = Fold(s.ToArray());
        int old = s.Peek();
        bool found = s.Contains(x);
        s.Clear();
        return unchecked(h * 13 + Fold(copy) + n + old + s.Count + (found ? 91 : 0));
    }

    public static int QueueOrder(int x)
    {
        var a = Data(x);
        var q = new Queue<int>(a);
        a[1] = 11;
        int n = q.Dequeue();
        q.Enqueue(6);
        GC.Collect();
        int[] copy = new int[5];
        q.CopyTo(copy, 1);
        int h = Fold(q.ToArray());
        int old = q.Peek();
        bool found = q.Contains(x);
        q.Clear();
        return unchecked(h * 13 + Fold(copy) + n + old + q.Count + (found ? 91 : 0));
    }

    public static int StackTry(int x)
    {
        var s = new Stack<int>();
        int h = s.TryPeek(out int a) ? 1 : 0;
        s.Push(x);
        s.Push(17);
        if (s.TryPeek(out int b)) h |= 2;
        if (s.TryPop(out int c)) h |= 4;
        if (s.TryPop(out int d)) h |= 8;
        int e = 51;
        if (s.TryPop(out e)) h |= 16;
        return unchecked(h + a * 19 + b * 11 + c * 23 + d * 3 + e);
    }

    public static int QueueTry(int x)
    {
        var q = new Queue<int>();
        int h = q.TryPeek(out int a) ? 1 : 0;
        q.Enqueue(x);
        q.Enqueue(17);
        if (q.TryPeek(out int b)) h |= 2;
        if (q.TryDequeue(out int c)) h |= 4;
        if (q.TryDequeue(out int d)) h |= 8;
        int e = 51;
        if (q.TryDequeue(out e)) h |= 16;
        return unchecked(h + a * 19 + b * 11 + c * 23 + d * 3 + e);
    }

    public static int StackCapacity(int x)
    {
        var s = new Stack<int>(2);
        s.Push(31);
        s.Push(x);
        s.Push(-4);
        int h = s.Capacity;
        h += s.EnsureCapacity(5) * 31;
        s.TrimExcess(6);
        h += s.Capacity * 17;
        s.TrimExcess();
        return unchecked(h + s.Capacity * 29 + s.Count + Fold(s.ToArray()));
    }

    public static int QueueCapacity(int x)
    {
        var q = new Queue<int>(2);
        q.Enqueue(31);
        q.Enqueue(x);
        q.Dequeue();
        q.Enqueue(14);
        q.Enqueue(-4);
        int h = q.Capacity;
        h += q.EnsureCapacity(5) * 31;
        q.TrimExcess(6);
        h += q.Capacity * 17;
        q.TrimExcess();
        return unchecked(h + q.Capacity * 29 + q.Count + Fold(q.ToArray()));
    }

    public static int Empty(int x)
    {
        int n = 0;
        var s = new Stack<int>();
        var q = new Queue<int>();
        try { q.Peek(); } catch (InvalidOperationException) { n |= 1; }
        try { q.Dequeue(); } catch (InvalidOperationException) { n |= 2; }
        try { s.Peek(); } catch (InvalidOperationException) { n |= 4; }
        try { s.Pop(); } catch (InvalidOperationException) { n |= 8; }
        return x ^ n;
    }

    public static int Invalid(int x)
    {
        var s = new Stack<int>(Data(x));
        var q = new Queue<int>(Data(x));
        int n = 0;
        try { q.TrimExcess(2); } catch (ArgumentOutOfRangeException) { n |= 1; }
        try { s.TrimExcess(1); } catch (ArgumentOutOfRangeException) { n |= 2; }
        try { q.CopyTo(null, 0); } catch (ArgumentNullException) { n |= 4; }
        try { s.CopyTo(Data(x), 1); } catch (ArgumentException) { n |= 8; }
        try { new Stack<int>(-1); } catch (ArgumentOutOfRangeException) { n |= 16; }
        try { new Queue<int>(null); } catch (ArgumentNullException) { n |= 32; }
        return x ^ n;
    }

    public static int Sequences(int x)
    {
        var q = new Queue<int>(E.Range(-3, 6));
        var s = new Stack<int>(E.Append(E.Repeat(x, 3), 5));
        return unchecked(q.Capacity * 11 + s.Capacity * 23 + Fold(q.ToArray()) * 7 + Fold(s.ToArray()));
    }

    public static int CrossCopy(int x)
    {
        var s = new Stack<int>(Data(x));
        var q = new Queue<int>(s);
        s.Clear();
        q.Dequeue();
        q.Enqueue(7);
        var b = new Stack<int>(q);
        int h = Fold(E.ToArray(E.Concat(q, b)));
        q.Clear();
        return unchecked(h + Fold(b.ToArray()) * 11 + b.Capacity);
    }

    public static int Live(int x)
    {
        var q = new Queue<int>(Data(x));
        var s = new Stack<int>(Data(9));
        var query = E.Skip(E.Concat(s, q), 1);
        q.Enqueue(x);
        s.Push(18);
        GC.Collect();
        int h = Fold(E.ToArray(query));
        q.Dequeue();
        s.Pop();
        return unchecked(h * 3 + Fold(E.ToArray(query)));
    }

    public static int Ring(int x)
    {
        var q = new Queue<int>(5);
        for (int i = 0; i < 5; ++i) q.Enqueue(i);
        int h = 1;
        for (int i = 0; i < 37; ++i)
        {
            h = unchecked(h * 19 + q.Dequeue());
            q.Enqueue(unchecked(x + i));
        }
        q.EnsureCapacity(11);
        q.TrimExcess(8);
        q.Enqueue(h);
        return unchecked(Fold(q.ToArray()) + h * 23 + q.Capacity);
    }

    public static int NullReceivers(int x)
    {
        Stack<int> s = null;
        Queue<int> q = null;
        int seen = 0;
        try { s.Push(17); } catch (NullReferenceException) { seen |= 1; }
        try { q.Enqueue(x); } catch (NullReferenceException) { seen |= 2; }
        return seen ^ x;
    }
}
