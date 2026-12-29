#nullable disable
using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;

public static class Entry
{
    private static int HashText(string s)
    {
        if (s == null) return -1;
        int h = s.Length;
        for (int i = 0; i < s.Length; ++i) h = unchecked(h * 31 + s[i]);
        return h;
    }

    private static int Fold32(int[] values)
    {
        int h = values.Length;
        for (int i = 0; i < values.Length; ++i) h = unchecked(h * 31 + values[i]);
        return h;
    }

    public static int IntCore(int x)
    {
        var s = new Stack<int>();
        int[] emptyArr = s.ToArray();
        int h = s.Count + s.Capacity * 3 + (object.ReferenceEquals(emptyArr, Array.Empty<int>()) ? 17 : 0);
        s.Push(x);
        s.Push(unchecked(x + 7));
        s.Push(-13);
        s.Push(42);
        s.Push(99); // triggers PushWithResize -> Grow (4 -> 8)
        h = unchecked(h * 17 + s.Count * 5 + s.Capacity * 11);
        int top = s.Peek();
        bool has1 = s.Contains(x);
        bool has2 = s.Contains(-999991);
        int popped = s.Pop();
        int[] arr = s.ToArray();
        int[] dst = new int[6];
        dst[0] = 77;
        s.CopyTo(dst, 1);
        h = unchecked(h * 31 + top + popped * 3 + Fold32(arr) * 7 + Fold32(dst) * 13 + (has1 ? 101 : 0) + (has2 ? 202 : 0));
        s.Clear();
        h = unchecked(h * 19 + s.Count + s.Capacity * 23 + (s.Contains(x) ? 303 : 0));
        return h;
    }

    public static int IntTryAndCapacity(int x)
    {
        var s = new Stack<int>(2);
        int h = s.Capacity * 100;
        int outVal = 55;
        if (s.TryPeek(out outVal)) h |= 1;
        h = unchecked(h + outVal * 7); // must be zeroed to 0
        outVal = 66;
        if (s.TryPop(out outVal)) h |= 2;
        h = unchecked(h + outVal * 11); // must be zeroed to 0

        s.Push(x);
        s.Push(unchecked(~x));
        s.Push(17); // resize 2 -> 4
        h = unchecked(h * 31 + s.Capacity);
        int ensured = s.EnsureCapacity(10);
        int unchanged = s.EnsureCapacity(5); // <= current, no Grow
        h = unchecked(h * 31 + ensured + unchanged * 2 + s.Capacity * 3);
        s.TrimExcess(7);
        s.TrimExcess(7); // no-op
        h = unchecked(h * 31 + s.Capacity);
        s.TrimExcess(); // 3 < (int)(7 * 0.9) = 6 -> resize to 3
        h = unchecked(h * 31 + s.Capacity);
        s.TrimExcess(); // 3 >= (int)(3 * 0.9) = 2 -> stays 3
        h = unchecked(h * 31 + s.Capacity);
        if (s.TryPeek(out int a)) h = unchecked(h * 31 + a);
        if (s.TryPop(out int b)) h = unchecked(h * 31 + b);
        if (s.TryPop(out int c)) h = unchecked(h * 31 + c);
        if (s.TryPop(out int d)) h = unchecked(h * 31 + d);
        int last = 99;
        bool more = s.TryPop(out last);
        return unchecked(h * 17 + last + (more ? 1 : 0) + s.Count);
    }

    public static int IntErrors(int x)
    {
        int h = 0;
        try { _ = new Stack<int>(-1); }
        catch (ArgumentOutOfRangeException e) { h = unchecked(h * 31 + HashText(e.ParamName) + HashText(e.Message) + e.HResult); }

        var s = new Stack<int>();
        try { _ = s.Pop(); }
        catch (InvalidOperationException e) { h = unchecked(h * 31 + HashText(e.Message) + e.HResult); }

        try { _ = s.Peek(); }
        catch (InvalidOperationException e) { h = unchecked(h * 31 + HashText(e.Message) + e.HResult); }

        try { _ = s.EnsureCapacity(-2); }
        catch (ArgumentOutOfRangeException e) { h = unchecked(h * 31 + HashText(e.ParamName) + HashText(e.Message)); }

        s.Push(x);
        s.Push(11);
        try { s.TrimExcess(-3); }
        catch (ArgumentOutOfRangeException e) { h = unchecked(h * 31 + HashText(e.ParamName) + HashText(e.Message)); }

        try { s.TrimExcess(1); }
        catch (ArgumentOutOfRangeException e) { h = unchecked(h * 31 + HashText(e.ParamName) + HashText(e.Message)); }

        try { s.CopyTo(null, 0); }
        catch (ArgumentNullException e) { h = unchecked(h * 31 + HashText(e.ParamName) + HashText(e.Message)); }

        try { s.CopyTo(new int[3], -1); }
        catch (ArgumentOutOfRangeException e) { h = unchecked(h * 31 + HashText(e.ParamName) + HashText(e.Message)); }

        try { s.CopyTo(new int[2], 1); }
        catch (ArgumentException e) { h = unchecked(h * 31 + HashText(e.Message)); }

        Stack<int> missing = null;
        try { missing.Push(x); }
        catch (NullReferenceException) { h = unchecked(h * 31 + 79); }

        return unchecked(h ^ x);
    }

    public static int LongStack(int x)
    {
        long v0 = ((long)x << 32) ^ 0x55AA33CC1122L;
        long v1 = long.MinValue;
        long v2 = long.MaxValue;
        long v3 = (long)x;
        long v4 = unchecked(v0 + 1L);

        var empty = new Stack<long>();
        int h = object.ReferenceEquals(empty.ToArray(), Array.Empty<long>()) ? 7 : 0;

        var s = new Stack<long>(2);
        s.Push(v0);
        s.Push(v1);
        s.Push(v2); // PushWithResize 2 -> 4
        s.Push(v3);
        s.Push(v4); // PushWithResize 4 -> 8
        h = unchecked(h * 31 + s.Count * 13 + s.Capacity * 29);
        bool hasMin = s.Contains(long.MinValue);
        bool hasMissing = s.Contains(123456789012345L);
        long top = s.Peek();
        long p1 = s.Pop();
        long[] arr = s.ToArray();
        long[] copy = new long[6];
        s.CopyTo(copy, 1);
        int ensured = s.EnsureCapacity(12);
        s.TrimExcess(6);
        s.TrimExcess();
        long t1 = -1L;
        bool ok1 = s.TryPeek(out t1);
        long t2 = -1L;
        bool ok2 = s.TryPop(out t2);
        s.Clear();
        long t3 = 777L;
        bool ok3 = s.TryPop(out t3);

        int fa = arr.Length;
        for (int i = 0; i < arr.Length; ++i)
            fa = unchecked(fa * 31 + (int)arr[i] + (int)(arr[i] >> 32) * 17);
        int fc = copy.Length;
        for (int i = 0; i < copy.Length; ++i)
            fc = unchecked(fc * 31 + (int)copy[i] + (int)(copy[i] >> 32) * 17);

        h = unchecked(h * 31 + (int)top + (int)(top >> 32) + (int)p1 + (int)(p1 >> 32));
        h = unchecked(h * 31 + fa + fc * 3 + ensured + s.Capacity);
        h = unchecked(h * 31 + (hasMin ? 1 : 0) + (hasMissing ? 2 : 0) + (ok1 ? 4 : 0) + (ok2 ? 8 : 0) + (ok3 ? 16 : 0));
        h = unchecked(h * 31 + (int)t1 + (int)(t1 >> 32) + (int)t2 + (int)(t2 >> 32) + (int)t3);
        try { _ = s.Pop(); } catch (InvalidOperationException e) { h = unchecked(h * 31 + HashText(e.Message)); }
        try { _ = new Stack<long>(-1); } catch (ArgumentOutOfRangeException e) { h = unchecked(h * 31 + HashText(e.ParamName)); }
        try { s.CopyTo(null, 0); } catch (ArgumentNullException e) { h = unchecked(h * 31 + HashText(e.ParamName)); }
        Stack<long> none = null;
        try { _ = none.Peek(); } catch (NullReferenceException) { h = unchecked(h * 31 + 109); }
        return h;
    }

    public static int StringStack(int x)
    {
        var s = new Stack<string>();
        int h = object.ReferenceEquals(s.ToArray(), Array.Empty<string>()) ? 13 : 0;
        string a = "alpha-" + x.ToString();
        string b = "beta";
        string c = null;
        string d = "gamma-" + (x & 7).ToString();
        string e = "delta";
        s.Push(a);
        s.Push(b);
        s.Push(c);
        s.Push(d);
        s.Push(e); // triggers PushWithResize 4 -> 8
        GC.Collect();

        string needle = "alpha" + "-" + x.ToString(); // distinct instance with equal content
        bool hasA = s.Contains(needle);
        bool hasNull = s.Contains(null);
        bool hasNo = s.Contains("absent");
        string top = s.Peek();
        string p1 = s.Pop();
        string p2 = null;
        bool ok2 = s.TryPop(out p2);
        string[] arr = s.ToArray();
        string[] copy = new string[5];
        s.CopyTo(copy, 1);

        h = unchecked(h * 31 + s.Count * 11 + s.Capacity * 17);
        h = unchecked(h * 31 + (hasA ? 1 : 0) + (hasNull ? 2 : 0) + (hasNo ? 4 : 0) + (ok2 ? 8 : 0));
        h = unchecked(h * 31 + HashText(top) + HashText(p1) * 3 + HashText(p2) * 5);
        for (int i = 0; i < arr.Length; ++i) h = unchecked(h * 31 + HashText(arr[i]));
        for (int i = 0; i < copy.Length; ++i) h = unchecked(h * 31 + HashText(copy[i]));

        s.Clear();
        GC.Collect();
        string after = "keep";
        bool okEmpty = s.TryPeek(out after);
        h = unchecked(h * 31 + (okEmpty ? 1 : 0) + HashText(after) + s.Count);
        try { _ = s.Peek(); } catch (InvalidOperationException ex) { h = unchecked(h * 31 + HashText(ex.Message)); }
        try { s.CopyTo(new string[1], 2); } catch (ArgumentOutOfRangeException ex) { h = unchecked(h * 31 + HashText(ex.ParamName)); }
        Stack<string> none = null;
        try { none.Clear(); } catch (NullReferenceException) { h = unchecked(h * 31 + 113); }
        return h;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference PushFresh(Stack<object> s)
    {
        object obj = new object();
        var w = new WeakReference(obj);
        s.Push(obj);
        return w;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool PeekMatches(Stack<object> s, WeakReference w)
    {
        return object.ReferenceEquals(s.Peek(), w.Target);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void PopDiscard(Stack<object> s)
    {
        _ = s.Pop();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool TryPopDiscard(Stack<object> s)
    {
        return s.TryPop(out _);
    }

    public static int ObjectGcLivenessAndPopClear(int x)
    {
        var s = new Stack<object>(1);
        WeakReference w0 = PushFresh(s);
        WeakReference w1 = PushFresh(s); // triggers PushWithResize 1 -> 2
        WeakReference w2 = PushFresh(s); // triggers PushWithResize 2 -> 4
        WeakReference w3 = PushFresh(s);
        WeakReference w4 = PushFresh(s); // triggers PushWithResize 4 -> 8
        GC.Collect();

        int mask = 0;
        if (w0.IsAlive && w1.IsAlive && w2.IsAlive && w3.IsAlive && w4.IsAlive) mask |= 1;
        if (PeekMatches(s, w4)) mask |= 2;

        // Pop clears _array[4] via IsReferenceOrContainsReferences -> w4 must die on GC!
        PopDiscard(s);
        GC.Collect();
        if (!w4.IsAlive) mask |= 4;
        if (w0.IsAlive && w1.IsAlive && w2.IsAlive && w3.IsAlive) mask |= 8;

        // TryPop clears _array[3] -> w3 must die on GC!
        bool popped = TryPopDiscard(s);
        GC.Collect();
        if (popped && !w3.IsAlive) mask |= 16;
        if (w0.IsAlive && w1.IsAlive && w2.IsAlive) mask |= 32;

        // EnsureCapacity + TrimExcess preserve live references across Array.Resize
        s.EnsureCapacity(16);
        s.TrimExcess();
        GC.Collect();
        if (w0.IsAlive && w1.IsAlive && w2.IsAlive) mask |= 64;

        // Clear calls Array.Clear(_array, 0, _size) -> w0, w1, w2 must ALL die on GC!
        s.Clear();
        GC.Collect();
        if (!w0.IsAlive && !w1.IsAlive && !w2.IsAlive) mask |= 128;

        return mask ^ x;
    }

    public static int ObjectContainsAndArrays(int x)
    {
        var s = new Stack<object>();
        int mask = object.ReferenceEquals(s.ToArray(), Array.Empty<object>()) ? 512 : 0;
        object o1 = new object();
        object o2 = new object();
        object o3 = new object();
        object boxed = (object)x;
        s.Push(o1);
        s.Push(null);
        s.Push(boxed);
        s.Push(o2);
        if (s.Contains(o1)) mask |= 1;
        if (s.Contains(null)) mask |= 2;
        if (s.Contains(o2)) mask |= 4;
        if (!s.Contains(o3)) mask |= 8;
        if (s.Contains((object)x)) mask |= 1024; // boxed value equality via Object.Equals

        object[] arr = s.ToArray();
        if (arr.Length == 4 && object.ReferenceEquals(arr[0], o2) && object.ReferenceEquals(arr[1], boxed) &&
            arr[2] == null && object.ReferenceEquals(arr[3], o1))
            mask |= 16;

        object[] copy = new object[6];
        s.CopyTo(copy, 1);
        if (copy[0] == null && object.ReferenceEquals(copy[1], o2) && object.ReferenceEquals(copy[2], boxed) &&
            copy[3] == null && object.ReferenceEquals(copy[4], o1) && copy[5] == null)
            mask |= 32;

        if (object.ReferenceEquals(s.Pop(), o2) && object.ReferenceEquals(s.Pop(), boxed) &&
            s.Pop() == null && object.ReferenceEquals(s.Pop(), o1))
            mask |= 64;

        object after = o3;
        if (!s.TryPop(out after) && after == null) mask |= 128;

        try { _ = s.Pop(); } catch (InvalidOperationException) { mask |= 256; }
        Stack<object> none = null;
        try { _ = none.ToArray(); } catch (NullReferenceException) { mask |= 2048; }
        return mask ^ x;
    }

    public static void Main()
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] tests = [
            IntCore,
            IntTryAndCapacity,
            IntErrors,
            LongStack,
            StringStack,
            ObjectGcLivenessAndPopClear,
            ObjectContainsAndArrays,
        ];
        foreach (var test in tests)
            Console.WriteLine("Entry\t" + test.Method.Name + "\t" + string.Join("\t", Array.ConvertAll(inputs, test)));
    }
}
