#nullable disable
using System;
using System.Collections.Generic;

public sealed class QueueBox
{
    public int Tag;
    public QueueBox(int tag) { Tag = tag; }
}

public static class Entry
{
    private static int Fold(int[] values)
    {
        int h = values.Length;
        for (int i = 0; i < values.Length; ++i)
            h = unchecked(h * 31 + values[i]);
        return h;
    }

    private static int FoldStrings(string[] values)
    {
        int h = values.Length;
        for (int i = 0; i < values.Length; ++i)
            h = unchecked(h * 31 + (values[i] == null ? -1 : values[i].Length * 7 + (values[i].Length > 0 ? values[i][0] : 0)));
        return h;
    }

    private static string MakeFresh(char prefix, int x)
    {
        char[] c = new char[4];
        c[0] = prefix;
        c[1] = (char)('a' + (x & 15));
        c[2] = (char)('A' + ((x >> 4) & 15));
        c[3] = (char)('0' + ((x >> 8) & 7));
        return new string(c);
    }

    public static int IntBasic(int x)
    {
        var q = new Queue<int>();
        int h = q.Count * 17 + q.Capacity * 19;
        h = unchecked(h * 31 + Fold(q.ToArray()));
        int peekMiss = 77;
        bool tp0 = q.TryPeek(out peekMiss);
        int deqMiss = 88;
        bool td0 = q.TryDequeue(out deqMiss);
        q.Enqueue(x);
        q.Enqueue(x ^ 13);
        q.Enqueue(x + 5);
        int p1 = q.Peek();
        bool tp1 = q.TryPeek(out int p2);
        bool c1 = q.Contains(x ^ 13);
        bool c2 = q.Contains(x ^ 99);
        int d1 = q.Dequeue();
        bool td1 = q.TryDequeue(out int d2);
        int[] copy = new int[5];
        q.CopyTo(copy, 2);
        int cap1 = q.EnsureCapacity(10);
        q.TrimExcess(5);
        int cap2 = q.Capacity;
        q.TrimExcess();
        int cap3 = q.Capacity;
        int arr = Fold(q.ToArray());
        q.Clear();
        h = unchecked(h * 31 + (tp0 ? 1 : 0) + (td0 ? 2 : 0) + peekMiss + deqMiss);
        h = unchecked(h * 31 + p1 + p2 + (tp1 ? 4 : 0) + (c1 ? 8 : 0) + (c2 ? 16 : 0));
        h = unchecked(h * 31 + d1 + d2 + (td1 ? 32 : 0) + Fold(copy) + cap1 * 3 + cap2 * 5 + cap3 * 7 + arr + q.Count);
        return h;
    }

    public static int IntWrapAndGrow(int x)
    {
        var q = new Queue<int>(4);
        q.Enqueue(10 + (x & 7));
        q.Enqueue(20 + (x & 7));
        q.Enqueue(30 + (x & 7));
        q.Enqueue(40 + (x & 7));
        int a = q.Dequeue();
        int b = q.Dequeue();
        // Now head=2, tail=0, size=2. Enqueue 2 more -> head=2, tail=2, size=4 (wrapped!).
        q.Enqueue(50 + (x & 7));
        q.Enqueue(60 + (x & 7));
        bool inFirstHalf = q.Contains(40 + (x & 7));
        bool inSecondHalf = q.Contains(60 + (x & 7));
        bool absent = q.Contains(10 + (x & 7));
        int wrappedArr = Fold(q.ToArray());
        int[] dest = new int[6];
        q.CopyTo(dest, 1);
        int wrappedCopy = Fold(dest);
        // Enqueue triggers Grow -> SetCapacity -> 2x Array.Copy linearizing wrapped halves!
        q.Enqueue(70 + (x & 7));
        int grownCap = q.Capacity;
        int grownArr = Fold(q.ToArray());
        // Wrap again with head > tail (head=3, tail=1) then TrimExcess
        var q2 = new Queue<int>(4);
        q2.Enqueue(1);
        q2.Enqueue(2);
        q2.Enqueue(3);
        q2.Dequeue();
        q2.Dequeue();
        q2.Dequeue();
        q2.Enqueue(4);
        q2.Enqueue(5); // head=3, tail=1, size=2
        q2.TrimExcess();
        int trimArr = Fold(q2.ToArray());
        int trimCap = q2.Capacity;
        return unchecked(a * 3 + b * 5 + (inFirstHalf ? 1 : 0) + (inSecondHalf ? 2 : 0) + (absent ? 4 : 0)
            + wrappedArr * 7 + wrappedCopy * 11 + grownCap * 13 + grownArr * 17 + trimArr * 19 + trimCap * 23);
    }

    public static int IntExceptions(int x)
    {
        int h = x & 15;
        var empty = new Queue<int>();
        try { empty.Dequeue(); h = unchecked(h * 31 - 1); }
        catch (InvalidOperationException e) { h = unchecked(h * 31 + e.Message.Length); }
        try { empty.Peek(); h = unchecked(h * 31 - 2); }
        catch (InvalidOperationException e) { h = unchecked(h * 31 + e.Message.Length); }
        try { _ = new Queue<int>(-1); h = unchecked(h * 31 - 3); }
        catch (ArgumentOutOfRangeException e) { h = unchecked(h * 31 + (e.ParamName == "capacity" ? 100 : 1) + e.Message.Length); }
        try { empty.EnsureCapacity(-5); h = unchecked(h * 31 - 4); }
        catch (ArgumentOutOfRangeException e) { h = unchecked(h * 31 + (e.ParamName == "capacity" ? 200 : 2) + e.Message.Length); }
        var q = new Queue<int>(4);
        q.Enqueue(1);
        q.Enqueue(2);
        q.Enqueue(3);
        try { q.TrimExcess(-2); h = unchecked(h * 31 - 5); }
        catch (ArgumentOutOfRangeException e) { h = unchecked(h * 31 + (e.ParamName == "capacity" ? 300 : 3) + e.Message.Length); }
        try { q.TrimExcess(2); h = unchecked(h * 31 - 6); }
        catch (ArgumentOutOfRangeException e) { h = unchecked(h * 31 + (e.ParamName == "capacity" ? 400 : 4) + e.Message.Length); }
        try { q.CopyTo(null, 0); h = unchecked(h * 31 - 7); }
        catch (ArgumentNullException e) { h = unchecked(h * 31 + (e.ParamName == "array" ? 500 : 5)); }
        try { q.CopyTo(new int[4], -1); h = unchecked(h * 31 - 8); }
        catch (ArgumentOutOfRangeException e) { h = unchecked(h * 31 + (e.ParamName == "arrayIndex" ? 600 : 6)); }
        try { q.CopyTo(new int[3], 1); h = unchecked(h * 31 - 9); }
        catch (ArgumentException) { h = unchecked(h * 31 + 700); }
        Queue<int> missing = null;
        try { missing.Enqueue(x); h = unchecked(h * 31 - 10); }
        catch (NullReferenceException) { h = unchecked(h * 31 + 800); }
        return h;
    }

    public static int StringBasic(int x)
    {
        var q = new Queue<string>();
        int h = q.Count * 17 + q.Capacity * 19 + FoldStrings(q.ToArray());
        string tmp = "init";
        h = unchecked(h * 31 + (q.TryPeek(out tmp) ? 1 : 0) + (tmp == null ? 2 : 0));
        tmp = "init2";
        h = unchecked(h * 31 + (q.TryDequeue(out tmp) ? 4 : 0) + (tmp == null ? 8 : 0));
        string s1 = MakeFresh('A', x);
        string s2 = MakeFresh('B', x);
        q.Enqueue(s1);
        q.Enqueue(null);
        q.Enqueue(s2);
        h = unchecked(h * 31 + (q.Peek() == s1 ? 16 : 0));
        if (q.TryPeek(out tmp)) h = unchecked(h + (tmp == s1 ? 32 : 0) + 64);
        // Value equality on fresh distinct equal string instances + null
        h = unchecked(h * 31 + (q.Contains(MakeFresh('B', x)) ? 1 : 0) + (q.Contains(null) ? 2 : 0) + (q.Contains(MakeFresh('Z', x)) ? 4 : 0));
        h = unchecked(h + (q.Dequeue() == s1 ? 8 : 0));
        if (q.TryDequeue(out tmp) && tmp == null) h = unchecked(h + 16);
        string[] copy = new string[4];
        q.CopyTo(copy, 1);
        int cap1 = q.EnsureCapacity(8);
        q.TrimExcess(3);
        int cap2 = q.Capacity;
        q.TrimExcess();
        h = unchecked(h * 31 + FoldStrings(copy) + FoldStrings(q.ToArray()) * 3 + cap1 * 5 + cap2 * 7 + q.Capacity * 11 + q.Count);
        return h;
    }

    private static WeakReference EnqueueFreshString(Queue<string> q, char prefix, int x)
    {
        string s = MakeFresh(prefix, x);
        q.Enqueue(s);
        return new WeakReference(s);
    }

    private static void DropDequeueString(Queue<string> q)
    {
        _ = q.Dequeue();
    }

    private static bool DropTryDequeueString(Queue<string> q)
    {
        return q.TryDequeue(out _);
    }

    public static int StringWrapClearGc(int x)
    {
        var q = new Queue<string>(4);
        WeakReference w1 = EnqueueFreshString(q, 'P', x);
        WeakReference w2 = EnqueueFreshString(q, 'Q', x);
        WeakReference w3 = EnqueueFreshString(q, 'R', x);
        WeakReference w4 = EnqueueFreshString(q, 'S', x);
        GC.Collect();
        int mask = 0;
        if (w1.IsAlive) mask |= 1;
        if (w2.IsAlive) mask |= 2;
        if (w3.IsAlive) mask |= 4;
        if (w4.IsAlive) mask |= 8;
        DropDequeueString(q);
        GC.Collect();
        if (!w1.IsAlive) mask |= 16;
        if (w2.IsAlive) mask |= 32;
        if (DropTryDequeueString(q)) mask |= 64;
        GC.Collect();
        if (!w2.IsAlive) mask |= 128;
        if (w3.IsAlive && w4.IsAlive) mask |= 256;
        // Now head=2, tail=0, size=2. Enqueue 2 -> head=2, tail=2 (wrapped!).
        WeakReference w5 = EnqueueFreshString(q, 'T', x);
        WeakReference w6 = EnqueueFreshString(q, 'U', x);
        bool cHeadHalf = q.Contains(MakeFresh('S', x));
        bool cTailHalf = q.Contains(MakeFresh('U', x));
        bool cGone = q.Contains(MakeFresh('P', x));
        int wrappedArr = FoldStrings(q.ToArray());
        // Grow on wrapped Queue<string> -> 2x Array.Copy (BulkMoveWithWriteBarrier)
        WeakReference w7 = EnqueueFreshString(q, 'V', x);
        int grownCap = q.Capacity;
        int grownArr = FoldStrings(q.ToArray());
        // Single-segment Clear (head=0 < tail=5) -> ClearWithReferences
        q.Clear();
        GC.Collect();
        if (!w3.IsAlive && !w4.IsAlive && !w5.IsAlive && !w6.IsAlive && !w7.IsAlive) mask |= 512;
        // Wrapped Clear (head >= tail) -> 2x Array.Clear -> ClearWithReferences
        var q2 = new Queue<string>(4);
        q2.Enqueue("x");
        q2.Enqueue("y");
        q2.Dequeue();
        q2.Dequeue();
        WeakReference a = EnqueueFreshString(q2, 'M', x);
        WeakReference b = EnqueueFreshString(q2, 'N', x);
        WeakReference c = EnqueueFreshString(q2, 'O', x); // head=2, tail=1, wrapped!
        GC.Collect();
        if (a.IsAlive && b.IsAlive && c.IsAlive) mask |= 1024;
        q2.Clear();
        GC.Collect();
        if (!a.IsAlive && !b.IsAlive && !c.IsAlive) mask |= 2048;
        return unchecked(mask * 31 + (cHeadHalf ? 1 : 0) + (cTailHalf ? 2 : 0) + (cGone ? 4 : 0)
            + wrappedArr * 7 + grownCap * 11 + grownArr * 13);
    }

    public static int StringExceptions(int x)
    {
        int h = x & 15;
        var empty = new Queue<string>();
        try { empty.Dequeue(); h = unchecked(h * 31 - 1); }
        catch (InvalidOperationException e) { h = unchecked(h * 31 + e.Message.Length); }
        try { empty.Peek(); h = unchecked(h * 31 - 2); }
        catch (InvalidOperationException e) { h = unchecked(h * 31 + e.Message.Length); }
        try { _ = new Queue<string>(-2); h = unchecked(h * 31 - 3); }
        catch (ArgumentOutOfRangeException e) { h = unchecked(h * 31 + (e.ParamName == "capacity" ? 100 : 1) + e.Message.Length); }
        try { empty.CopyTo(null, 0); h = unchecked(h * 31 - 4); }
        catch (ArgumentNullException e) { h = unchecked(h * 31 + (e.ParamName == "array" ? 200 : 2)); }
        Queue<string> missing = null;
        try { missing.Peek(); h = unchecked(h * 31 - 5); }
        catch (NullReferenceException) { h = unchecked(h * 31 + 300); }
        return h;
    }

    public static int ObjectBasicAndWrap(int x)
    {
        var q = new Queue<object>(4);
        object o1 = new object();
        object o2 = new QueueBox(x);
        object o3 = MakeFresh('K', x);
        object o4 = null;
        q.Enqueue(o1);
        q.Enqueue(o2);
        q.Enqueue(o3);
        q.Enqueue(o4);
        object d1 = q.Dequeue();
        bool td1 = q.TryDequeue(out object d2);
        object o5 = new QueueBox(x + 1);
        object o6 = new object();
        // Wrapped: head=2, tail=2, size=4 -> [o3, null, o5, o6]
        q.Enqueue(o5);
        q.Enqueue(o6);
        bool cStrVal = q.Contains(MakeFresh('K', x)); // string in Queue<object> matches by value!
        bool cNull = q.Contains(null);
        bool cSameRef = q.Contains(o6);
        bool cDiffRef = q.Contains(new object());
        bool cOldRef = q.Contains(o1);
        object[] arr1 = q.ToArray();
        object[] dst = new object[6];
        q.CopyTo(dst, 1);
        // Trigger Grow on wrapped Queue<object> -> 2x Array.Copy (BulkMoveWithWriteBarrier)
        object o7 = new QueueBox(x + 2);
        q.Enqueue(o7);
        int cap1 = q.Capacity;
        object p1 = q.Peek();
        bool tp1 = q.TryPeek(out object p2);
        int cap2 = q.EnsureCapacity(12);
        q.TrimExcess(6);
        int cap3 = q.Capacity;
        q.TrimExcess();
        int cap4 = q.Capacity;
        int h = 0;
        if (object.ReferenceEquals(d1, o1)) h |= 1;
        if (td1 && object.ReferenceEquals(d2, o2)) h |= 2;
        if (cStrVal) h |= 4;
        if (cNull) h |= 8;
        if (cSameRef) h |= 16;
        if (!cDiffRef) h |= 32;
        if (!cOldRef) h |= 64;
        if (arr1.Length == 4 && object.ReferenceEquals(arr1[0], o3) && arr1[1] == null && object.ReferenceEquals(arr1[3], o6)) h |= 128;
        if (object.ReferenceEquals(dst[1], o3) && dst[2] == null && object.ReferenceEquals(dst[4], o6)) h |= 256;
        if (object.ReferenceEquals(p1, o3) && tp1 && object.ReferenceEquals(p2, o3)) h |= 512;
        return unchecked(h * 31 + cap1 * 3 + cap2 * 5 + cap3 * 7 + cap4 * 11 + q.Count);
    }

    private static WeakReference EnqueueBox(Queue<object> q, int tag)
    {
        var b = new QueueBox(tag);
        q.Enqueue(b);
        return new WeakReference(b);
    }

    private static void DropDequeueObj(Queue<object> q)
    {
        _ = q.Dequeue();
    }

    private static bool DropTryDequeueObj(Queue<object> q)
    {
        return q.TryDequeue(out _);
    }

    public static int ObjectSlotClearGc(int x)
    {
        var q = new Queue<object>(4);
        WeakReference w1 = EnqueueBox(q, x + 1);
        WeakReference w2 = EnqueueBox(q, x + 2);
        WeakReference w3 = EnqueueBox(q, x + 3);
        WeakReference w4 = EnqueueBox(q, x + 4);
        GC.Collect();
        int mask = 0;
        if (w1.IsAlive && w2.IsAlive && w3.IsAlive && w4.IsAlive) mask |= 1;
        // Dequeue clears _array[0] via IsReferenceOrContainsReferences + initobj + stelem
        DropDequeueObj(q);
        GC.Collect();
        if (!w1.IsAlive && w2.IsAlive && w3.IsAlive && w4.IsAlive) mask |= 2;
        // TryDequeue clears _array[1]
        if (DropTryDequeueObj(q)) mask |= 4;
        GC.Collect();
        if (!w2.IsAlive && w3.IsAlive && w4.IsAlive) mask |= 8;
        // Wrap around (head=2, tail=2) then Clear -> 2x Array.Clear -> ClearWithReferences
        WeakReference w5 = EnqueueBox(q, x + 5);
        WeakReference w6 = EnqueueBox(q, x + 6);
        GC.Collect();
        if (w3.IsAlive && w4.IsAlive && w5.IsAlive && w6.IsAlive) mask |= 16;
        q.Clear();
        GC.Collect();
        if (!w3.IsAlive && !w4.IsAlive && !w5.IsAlive && !w6.IsAlive) mask |= 32;
        // Single-segment Clear (head=0 < tail=2) -> 1x Array.Clear -> ClearWithReferences
        WeakReference w7 = EnqueueBox(q, x + 7);
        WeakReference w8 = EnqueueBox(q, x + 8);
        GC.Collect();
        if (w7.IsAlive && w8.IsAlive) mask |= 64;
        q.Clear();
        GC.Collect();
        if (!w7.IsAlive && !w8.IsAlive) mask |= 128;
        return unchecked(mask * 31 + q.Count + q.Capacity);
    }

    public static int ObjectExceptions(int x)
    {
        int h = x & 15;
        var empty = new Queue<object>();
        try { empty.Dequeue(); h = unchecked(h * 31 - 1); }
        catch (InvalidOperationException e) { h = unchecked(h * 31 + e.Message.Length); }
        try { empty.Peek(); h = unchecked(h * 31 - 2); }
        catch (InvalidOperationException e) { h = unchecked(h * 31 + e.Message.Length); }
        try { _ = new Queue<object>(-3); h = unchecked(h * 31 - 3); }
        catch (ArgumentOutOfRangeException e) { h = unchecked(h * 31 + (e.ParamName == "capacity" ? 100 : 1) + e.Message.Length); }
        try { empty.EnsureCapacity(-1); h = unchecked(h * 31 - 4); }
        catch (ArgumentOutOfRangeException e) { h = unchecked(h * 31 + (e.ParamName == "capacity" ? 200 : 2) + e.Message.Length); }
        try { empty.CopyTo(null, 0); h = unchecked(h * 31 - 5); }
        catch (ArgumentNullException e) { h = unchecked(h * 31 + (e.ParamName == "array" ? 300 : 3)); }
        var q = new Queue<object>(2);
        q.Enqueue(new object());
        q.Enqueue(new object());
        try { q.TrimExcess(1); h = unchecked(h * 31 - 6); }
        catch (ArgumentOutOfRangeException e) { h = unchecked(h * 31 + (e.ParamName == "capacity" ? 400 : 4) + e.Message.Length); }
        try { q.CopyTo(new object[2], 1); h = unchecked(h * 31 - 7); }
        catch (ArgumentException) { h = unchecked(h * 31 + 500); }
        Queue<object> missing = null;
        try { missing.Clear(); h = unchecked(h * 31 - 8); }
        catch (NullReferenceException) { h = unchecked(h * 31 + 600); }
        return h;
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = { 0, 1, -1, int.MinValue, int.MaxValue };
        Converter<int, int>[] runs = {
            IntBasic, IntWrapAndGrow, IntExceptions,
            StringBasic, StringWrapClearGc, StringExceptions,
            ObjectBasicAndWrap, ObjectSlotClearGc, ObjectExceptions
        };
        foreach (var run in runs)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
