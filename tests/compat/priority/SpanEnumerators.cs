using System;

public static class SpanEnumeratorCases
{
    public static int Writable(int x)
    {
        int[] data = new int[6];
        data[2] = x;
        var span = new Span<int>(data, 1, 3);
        var it = span.GetEnumerator();
        if (!it.MoveNext()) return -1;
        it.Current = 37;
        var copy = it;
        if (!it.MoveNext()) return -2;
        it.Current ^= 71;
        if (copy.Current != 37 || !it.MoveNext()) return -3;
        it.Current = 83;
        if (it.MoveNext() || it.MoveNext() || it.Current != 83) return -4;
        if (!copy.MoveNext()) return -5;
        return unchecked(data[1] + 3 * copy.Current + 7 * data[3]);
    }

    public static int ReadOnly(int x)
    {
        int[] data = new int[6];
        data[1] = 3;
        data[3] = 11;
        ReadOnlySpan<int> span = new ReadOnlySpan<int>(data, 1, 3);
        var it = span.GetEnumerator();
        int sum = 0;
        data[2] = x;
        while (it.MoveNext()) sum = unchecked(sum * 19 + it.Current);
        return unchecked(sum + 5 * it.Current);
    }

    public static int EmptyAndBeforeStart(int x)
    {
        int mask = 0;
        var empty = ReadOnlySpan<int>.Empty.GetEnumerator();
        if (empty.MoveNext()) return -1;
        try { mask += empty.Current; }
        catch (IndexOutOfRangeException) { mask |= 1; }
        var it = new Span<int>(new int[1]).GetEnumerator();
        try { it.Current = x; }
        catch (IndexOutOfRangeException) { mask |= 2; }
        return x ^ mask;
    }

    public static int StackIteration(int x)
    {
        Span<int> stack = stackalloc int[4];
        stack[0] = x;
        stack[1] = 17;
        stack[2] = 19;
        stack[3] = 23;
        var it = stack.Slice(1).GetEnumerator();
        while (it.MoveNext()) it.Current ^= x;
        ReadOnlySpan<int> all = stack;
        var read = all.GetEnumerator();
        int result = 0;
        while (read.MoveNext()) result = unchecked(result * 3 + read.Current);
        return result;
    }

    public static int OnlyEnumerator(int x)
    {
        var it = new Span<int>(new int[2]).GetEnumerator();
        if (!it.MoveNext()) return -1;
        it.Current = x;
        GC.Collect();
        return it.Current;
    }

    public static int ReferenceConstructor(int x)
    {
        int[] data = new int[4];
        data[2] = x;
        Span<int> one = new Span<int>(ref data[2]);
        ReadOnlySpan<int> read = new ReadOnlySpan<int>(in data[2]);
        one[0] ^= 101;
        if (read[0] != data[2] || read.Length != 1 || one.Length != 1) return -1;
        try { return one[1]; }
        catch (IndexOutOfRangeException) { return read[0]; }
    }

    public static int BoxedCell(int x)
    {
        var box = new System.Runtime.CompilerServices.StrongBox<int>(x);
        var writable = new Span<int>(ref box.Value);
        var read = new ReadOnlySpan<int>(in box.Value);
        var it = writable.GetEnumerator();
        if (!it.MoveNext()) return -1;
        writable.Fill(x ^ 29);
        GC.Collect();
        if (box.Value != (x ^ 29) || read[0] != it.Current) return -2;
        it.Current = unchecked(it.Current * 13);
        if (read.GetPinnableReference() != box.Value) return -3;
        if (read.Slice(0, 0) == read.Slice(1) || !read.Slice(1).IsEmpty) return -4;
        return read.ToArray()[0];
    }

    public static int TemporaryBox(int x)
    {
        var only = new Span<int>(ref new System.Runtime.CompilerServices.StrongBox<int>(x).Value).GetEnumerator();
        if (!only.MoveNext()) return -1;
        GC.Collect();
        only.Current ^= 41;
        return only.Current;
    }

    public static unsafe int PointerConstructor(int x)
    {
        int* data = stackalloc int[4];
        data[1] = x;
        data[2] = 43;
        ReadOnlySpan<int> pair = new ReadOnlySpan<int>(data + 1, 2);
        return unchecked(pair[0] + pair[1] * pair.Length);
    }

    public static int CastUp(int x)
    {
        string[] data = new string[5];
        data[1] = "old";
        data[3] = "last";
        ReadOnlySpan<string> source = new ReadOnlySpan<string>(data, 1, 3);
        ReadOnlySpan<object> objects = ReadOnlySpan<object>.CastUp<string>(source);
        if (objects != ReadOnlySpan<object>.CastUp<string>(source) || objects.Length != 3) return -1;
        data[1] = x < 0 ? "new" : "changed";
        GC.Collect();
        if (objects[1] != null || objects.GetPinnableReference() == null) return -2;
        if (ReadOnlySpan<object>.CastUp<string>(default) != ReadOnlySpan<object>.Empty) return -3;
        return string.Join("-", objects).Length + 3 * string.Join("-", objects.Slice(2)).Length
            + 5 * string.Format("{2}|{0}", objects).Length;
    }
}
