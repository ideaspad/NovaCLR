using System;
using System.Buffers;

public static class SpanCases
{
    private static int[] Data(int x)
    {
        int[] a = new int[7];
        a[0] = x;
        a[1] = -1;
        a[2] = 1;
        a[3] = x;
        a[4] = 0;
        a[5] = 1;
        a[6] = x;
        return a;
    }

    public static int Views(int x)
    {
        int[] a = Data(x);
        Span<int> full = a.AsSpan();
        Span<int> tail = a.AsSpan(2);
        Span<int> part = a.AsSpan(2, 3);
        ReadOnlySpan<int> ro = a;
        ReadOnlySpan<int> sub = part;
        return (full == a.AsSpan() ? 1 : 0) + (tail != part ? 2 : 0)
            + (sub == ro.Slice(2, 3) ? 4 : 0) + (sub != ro ? 8 : 0)
            + (Span<int>.Empty == full.Slice(0, 0) ? 16 : 0)
            + (ReadOnlySpan<int>.Empty != ro.Slice(7) ? 32 : 0)
            + (full.Overlaps(part, out int i) ? 100 * i : 0)
            + (sub.Overlaps(ro, out int j) ? 1000 * j : 0)
            + (part.Overlaps(ro.Slice(5)) ? 64 : 0) + (ro.Overlaps(Data(x)) ? 128 : 0);
    }

    public static int Indexed(int x)
    {
        int[] a = Data(x);
        int n = x & 3;
        Index left = new Index(n, false);
        Index right = Index.FromEnd(n);
        Range interval = new Range(left, right);
        Span<int> slice = a.AsSpan(interval);
        slice[0] ^= 57;
        return unchecked(a[n] + 3 * slice.Length + 5 * a.AsSpan(left).Length
            + 7 * a.AsSpan(right).Length + 11 * a.AsSpan(n..^n).Length
            + 13 * a.AsSpan(n..).Length + 17 * a.AsSpan(..n).Length + 19 * a.AsSpan(..).Length
            + 23 * interval.Start.Value + 29 * interval.End.Value
            + (interval.End.IsFromEnd ? 31 : 0) + 37 * right.GetOffset(x));
    }

    public static int IndexIdentity(int x)
    {
        int n = x & 3;
        Index left = Index.FromStart(n);
        Index right = new Index(n, true);
        Index start = Index.Start;
        Index end = Index.End;
        Range a = System.Range.StartAt(left);
        Range b = System.Range.EndAt(right);
        return (left.Equals(right) ? 1 : 0) + (left.Equals(start) ? 2 : 0)
            + (right.Equals(end) ? 4 : 0) + (a.Equals(b) ? 8 : 0)
            + (a.Equals(System.Range.All) ? 16 : 0) + (b.Equals(new Range(start, right)) ? 32 : 0)
            + 41 * left.GetOffset(x) + 43 * right.GetOffset(x);
    }

    public static int InvalidIndices(int x)
    {
        int[] a = Data(x);
        int[] missing = null;
        int result = missing.AsSpan(0..0).Length + missing.AsSpan(Index.Start).Length;
        try { a.AsSpan(Index.FromEnd(8)); }
        catch (ArgumentOutOfRangeException) { result |= 1; }
        try { a.AsSpan(3..2); }
        catch (ArgumentOutOfRangeException) { result |= 2; }
        try { a.AsSpan(..8); }
        catch (ArgumentOutOfRangeException) { result |= 4; }
        try { missing.AsSpan(Index.End); }
        catch (ArgumentNullException) { result |= 8; }
        try { missing.AsSpan(0..^0); }
        catch (ArgumentNullException) { result |= 16; }
        try { Index.FromStart(-1); }
        catch (ArgumentOutOfRangeException) { result |= 32; }
        try { Index.FromEnd(int.MinValue); }
        catch (ArgumentOutOfRangeException) { result |= 64; }
        return result ^ x;
    }

    public static int RangeOffsets(int x)
    {
        Range slice = 2..^1;
        var pair = slice.GetOffsetAndLength(7);
        int result = 3 * pair.Offset + 5 * pair.Length;
        try
        {
            var dynamicPair = slice.GetOffsetAndLength(x);
            return unchecked(result + 7 * dynamicPair.Offset + 11 * dynamicPair.Length);
        }
        catch (ArgumentOutOfRangeException) { return result ^ x; }
    }

    public static int SegmentViews(int x)
    {
        int[] data = Data(x);
        var segment = new ArraySegment<int>(data, 1, 5);
        Span<int> alias = segment;
        ReadOnlySpan<int> snapshot = segment;
        Span<int> all = segment.AsSpan();
        Span<int> tail = segment.AsSpan(2);
        Span<int> pair = segment.AsSpan(2, 2);
        Span<int> fromEnd = segment.AsSpan(^3);
        Span<int> middle = segment.AsSpan(1..^1);
        if (alias != all || snapshot != data.AsSpan(1, 5) || tail != fromEnd) return -1;
        pair[0] ^= 31;
        middle[2] = ~x;
        return unchecked(data[3] + 3 * data[4] + 5 * alias[2] + 7 * snapshot[3]
            + 11 * pair.Length + 13 * tail.Length + 17 * middle.Length + 19 * all[4]);
    }

    public static int SegmentBounds(int x)
    {
        var segment = new ArraySegment<int>(Data(x), 2, 3);
        ArraySegment<int> missing = default;
        int result = missing.AsSpan(..).Length + missing.AsSpan(Index.End).Length;
        try { segment.AsSpan(-1); }
        catch (ArgumentOutOfRangeException) { result |= 1; }
        try { segment.AsSpan(2, 2); }
        catch (ArgumentOutOfRangeException) { result |= 2; }
        try { segment.AsSpan(..4); }
        catch (ArgumentOutOfRangeException) { result |= 4; }
        try { segment.AsSpan(^4); }
        catch (ArgumentOutOfRangeException) { result |= 8; }
        try { missing.AsSpan(^1); }
        catch (ArgumentOutOfRangeException) { result |= 16; }
        return result ^ x;
    }

    public static int Pinnable(int x)
    {
        Span<int> a = Data(x);
        Span<int> stack = stackalloc int[3];
        Span<int> middle = stack.Slice(1);
        middle.GetPinnableReference() = x;
        a.Slice(3).GetPinnableReference() ^= stack[1] + 3;
        ReadOnlySpan<int> view = a.Slice(3);
        ReadOnlySpan<int> tail = middle;
        return unchecked(17 * view.GetPinnableReference() + 19 * tail.GetPinnableReference() + a[3]);
    }

    // SearchValues<int> cannot be built by the public .NET 10 factories.
    // Only the null-parameter contract is exercised here.
    public static int NullSearchValues(int x)
    {
        ReadOnlySpan<int> span = Data(x);
        int result = 0;
        try { span.ContainsAny((SearchValues<int>)null); }
        catch (ArgumentNullException) { result |= 1; }
        try { span.ContainsAnyExcept((SearchValues<int>)null); }
        catch (ArgumentNullException) { result |= 2; }
        try { span.IndexOfAny((SearchValues<int>)null); }
        catch (ArgumentNullException) { result |= 4; }
        try { span.LastIndexOfAny((SearchValues<int>)null); }
        catch (ArgumentNullException) { result |= 8; }
        try { span.IndexOfAnyExcept((SearchValues<int>)null); }
        catch (ArgumentNullException) { result |= 16; }
        try { span.LastIndexOfAnyExcept((SearchValues<int>)null); }
        catch (ArgumentNullException) { result |= 32; }
        try { span.CountAny((SearchValues<int>)null); }
        catch (ArgumentNullException) { result |= 64; }
        return result ^ x;
    }

    public static int Copies(int x)
    {
        Span<int> a = Data(x);
        ReadOnlySpan<int> b = a;
        a.Slice(0, 5).CopyTo(a.Slice(2));
        if (!b.Slice(2).TryCopyTo(a)) return -1;
        if (a.TryCopyTo(a.Slice(1))) return -2;
        int[] c = a.ToArray();
        int[] d = b.ToArray();
        a.Clear();
        b.CopyTo(c);
        a.Slice(1, 3).Fill(x);
        d.CopyTo(a);
        return unchecked(c[3] + a[0] * 7 - a[3] * 11 + d[5] * 13);
    }

    public static int Mutate(int x)
    {
        Span<int> a = stackalloc int[7];
        a.Fill(x);
        a.Slice(1, 2).Clear();
        a[6] = -1;
        a.Replace(0, 3);
        a.Reverse();
        int first = a[0];
        a.Sort();
        ReadOnlySpan<int> b = a;
        int[] copy = Data(x);
        b.Replace(copy.AsSpan(), x, ~x);
        return unchecked(first + 3 * a[0] + 11 * a[2] + 17 * a[6] + 7 * copy[3]);
    }

    public static int Bounds(int x)
    {
        Span<int> a = Data(x);
        ReadOnlySpan<int> b = a;
        ReadOnlySpan<int> slice = b.Slice(1, 2);
        int value = (a.Contains(-1) ? 1 : 0) + (b.Contains(0) ? 2 : 0);
        value += 3 * a.IndexOf(1) + 5 * a.LastIndexOf(0) + 7 * b.IndexOf(-1) + 11 * b.LastIndexOf(1);
        value += 13 * a.IndexOf(slice) + 17 * b.IndexOf(slice) + 19 * a.LastIndexOf(slice) + 23 * b.LastIndexOf(slice);
        return value + 29 * a.Count(1) + 31 * b.Count(x) + 37 * a.Count(slice) + 41 * b.Count(slice)
            + 43 * b.CountAny(slice);
    }

    public static int Pairs(int x)
    {
        Span<int> a = Data(x);
        ReadOnlySpan<int> b = a;
        ReadOnlySpan<int> p = b.Slice(1, 2);
        return (a.ContainsAny(3, 4) ? 1 : 0) + (b.ContainsAny(x, 4) ? 2 : 0)
            + (a.ContainsAny(-1, 3, 4) ? 4 : 0) + (b.ContainsAny(3, 4, 5) ? 8 : 0)
            + (a.ContainsAny(p) ? 16 : 0) + (b.ContainsAny(p) ? 32 : 0)
            + 3 * a.IndexOfAny(0, 1) + 5 * b.IndexOfAny(0, 1)
            + 7 * a.IndexOfAny(-1, 0, 1) + 11 * b.IndexOfAny(-1, 0, 1)
            + 13 * a.IndexOfAny(p) + 17 * b.IndexOfAny(p)
            + 19 * a.LastIndexOfAny(0, 1) + 23 * b.LastIndexOfAny(0, 1)
            + 29 * a.LastIndexOfAny(-1, 0, 1) + 31 * b.LastIndexOfAny(-1, 0, 1)
            + 37 * a.LastIndexOfAny(p) + 41 * b.LastIndexOfAny(p);
    }

    public static int Except(int x)
    {
        Span<int> a = Data(x);
        ReadOnlySpan<int> b = a;
        ReadOnlySpan<int> p = b.Slice(1, 2);
        return (a.ContainsAnyExcept(x) ? 1 : 0) + (b.ContainsAnyExcept(x) ? 2 : 0)
            + (a.ContainsAnyExcept(0, 1) ? 4 : 0) + (b.ContainsAnyExcept(0, 1) ? 8 : 0)
            + (a.ContainsAnyExcept(-1, 0, 1) ? 16 : 0) + (b.ContainsAnyExcept(-1, 0, 1) ? 32 : 0)
            + (a.ContainsAnyExcept(p) ? 64 : 0) + (b.ContainsAnyExcept(p) ? 128 : 0)
            + 3 * a.IndexOfAnyExcept(0) + 5 * b.IndexOfAnyExcept(1)
            + 7 * a.IndexOfAnyExcept(0, 1) + 11 * b.IndexOfAnyExcept(0, 1)
            + 13 * a.IndexOfAnyExcept(-1, 0, 1) + 17 * b.IndexOfAnyExcept(-1, 0, 1)
            + 19 * a.IndexOfAnyExcept(p) + 23 * b.IndexOfAnyExcept(p)
            + 29 * a.LastIndexOfAnyExcept(0) + 31 * b.LastIndexOfAnyExcept(1)
            + 37 * a.LastIndexOfAnyExcept(0, 1) + 41 * b.LastIndexOfAnyExcept(0, 1)
            + 43 * a.LastIndexOfAnyExcept(-1, 0, 1) + 47 * b.LastIndexOfAnyExcept(-1, 0, 1)
            + 53 * a.LastIndexOfAnyExcept(p) + 59 * b.LastIndexOfAnyExcept(p);
    }

    public static int Range(int x)
    {
        Span<int> a = Data(x);
        ReadOnlySpan<int> b = a;
        return (a.ContainsAnyInRange(-1, x) ? 1 : 0) + (b.ContainsAnyInRange(x, 1) ? 2 : 0)
            + (a.ContainsAnyExceptInRange(-1, 1) ? 4 : 0) + (b.ContainsAnyExceptInRange(1, -1) ? 8 : 0)
            + 3 * a.IndexOfAnyInRange(-1, 1) + 5 * b.IndexOfAnyInRange(x, 1)
            + 7 * a.LastIndexOfAnyInRange(-1, 1) + 11 * b.LastIndexOfAnyInRange(x, 1)
            + 13 * a.IndexOfAnyExceptInRange(-1, 1) + 17 * b.IndexOfAnyExceptInRange(x, 1)
            + 19 * a.LastIndexOfAnyExceptInRange(-1, 1) + 23 * b.LastIndexOfAnyExceptInRange(x, 1);
    }

    public static int Compare(int x)
    {
        Span<int> a = Data(x);
        ReadOnlySpan<int> b = a;
        ReadOnlySpan<int> p = Data(0);
        return (a.StartsWith(p.Slice(0, 2)) ? 1 : 0) + (b.StartsWith(p) ? 2 : 0)
            + (a.EndsWith(p.Slice(5)) ? 4 : 0) + (b.EndsWith(p) ? 8 : 0)
            + (b.StartsWith(x) ? 16 : 0) + (b.EndsWith(1) ? 32 : 0)
            + (a.SequenceEqual(p) ? 64 : 0) + (b.SequenceEqual(p) ? 128 : 0)
            + 3 * a.CommonPrefixLength(p) + 5 * b.CommonPrefixLength(p)
            + 7 * a.SequenceCompareTo(p) + 11 * b.SequenceCompareTo(p.Slice(0, 3));
    }

    public static int Trim(int x)
    {
        Span<int> a = Data(x);
        ReadOnlySpan<int> b = a;
        ReadOnlySpan<int> p = b.Slice(1, 2);
        int result = a.Trim(x).Length + 3 * b.Trim(x).Length
            + 5 * a.TrimStart(x).Length + 7 * b.TrimStart(x).Length
            + 11 * a.TrimEnd(x).Length + 13 * b.TrimEnd(x).Length
            + 17 * a.Trim(p).Length + 19 * b.Trim(p).Length
            + 23 * a.TrimStart(p).Length + 29 * b.TrimStart(p).Length
            + 31 * a.TrimEnd(p).Length + 37 * b.TrimEnd(p).Length;
        a.Trim(x)[0] = 71;
        return unchecked(result + 41 * b[1] + 43 * b[2]);
    }

    public static int EmptyAndRepeated(int x)
    {
        Span<int> a = Data(x);
        a.Fill(x);
        ReadOnlySpan<int> b = a;
        ReadOnlySpan<int> e = b.Slice(7);
        return a.Count(b.Slice(1, 2)) + 3 * b.Count(e) + 5 * b.IndexOf(e)
            + 7 * b.LastIndexOf(e) + 11 * b.LastIndexOf(b.Slice(0, 3))
            + 13 * e.IndexOf(x) + 17 * b.Trim(x).Length + 19 * a.Trim(e).Length
            + 23 * a.IndexOfAnyExcept(e) + 29 * b.LastIndexOfAny(e);
    }

    public static int DefaultComparer(int x)
    {
        ReadOnlySpan<int> a = Data(x);
        ReadOnlySpan<int> p = Data(0);
        return (a.Contains(0, null) ? 1 : 0) + (a.StartsWith(1, null) ? 2 : 0)
            + (a.StartsWith(p, null) ? 4 : 0) + (a.EndsWith(-1, null) ? 8 : 0)
            + (a.EndsWith(p, null) ? 16 : 0) + (a.SequenceEqual(p, null) ? 32 : 0)
            + 3 * a.CommonPrefixLength(p, null) + 5 * a.SequenceCompareTo(p, null)
            + 7 * a.IndexOf(0, null) + 11 * a.LastIndexOf(1, null)
            + 13 * a.IndexOf(p, null) + 17 * a.LastIndexOf(p, null)
            + 19 * a.Count(0, null) + 23 * a.Count(p, null) + 29 * a.CountAny(p, null);
    }

    public static int DefaultSetComparer(int x)
    {
        ReadOnlySpan<int> a = Data(x);
        ReadOnlySpan<int> p = a.Slice(1, 2);
        return (a.ContainsAny(0, 1, null) ? 1 : 0) + (a.ContainsAny(5, 6, 7, null) ? 2 : 0)
            + (a.ContainsAny(p, null) ? 4 : 0) + (a.ContainsAnyExcept(1, null) ? 8 : 0)
            + (a.ContainsAnyExcept(x, 0, null) ? 16 : 0)
            + (a.ContainsAnyExcept(-1, 0, 1, null) ? 32 : 0) + (a.ContainsAnyExcept(p, null) ? 64 : 0)
            + 3 * a.IndexOfAny(0, 1, null) + 5 * a.IndexOfAny(0, 1, -1, null) + 7 * a.IndexOfAny(p, null)
            + 11 * a.LastIndexOfAny(0, 1, null) + 13 * a.LastIndexOfAny(0, 1, -1, null)
            + 17 * a.LastIndexOfAny(p, null) + 19 * a.IndexOfAnyExcept(x, null)
            + 23 * a.IndexOfAnyExcept(x, 1, null) + 29 * a.IndexOfAnyExcept(x, 1, -1, null)
            + 31 * a.IndexOfAnyExcept(p, null) + 37 * a.LastIndexOfAnyExcept(x, null)
            + 41 * a.LastIndexOfAnyExcept(x, 1, null) + 43 * a.LastIndexOfAnyExcept(x, 1, -1, null)
            + 47 * a.LastIndexOfAnyExcept(p, null);
    }

    public static int DefaultReplace(int x)
    {
        Span<int> a = Data(x);
        ReadOnlySpan<int> b = a;
        a.Replace(x, 17, null);
        Span<int> copy = Data(0);
        b.Replace(copy, 17, 11, null);
        return 3 * a[0] + 5 * a[1] + 7 * copy[6] + 11 * copy[2];
    }

    public static int Ordered(int x)
    {
        Span<int> keys = Data(x);
        Span<int> items = stackalloc int[7];
        for (int i = 0; i < items.Length; ++i) items[i] = i;
        keys.Sort<int, int>(items);
        ReadOnlySpan<int> view = keys;
        int value = keys.BinarySearch<int, int>(x) + 3 * view.BinarySearch<int, int>(2)
            + 7 * view.Slice(1, 4).BinarySearch<int, int>(0) + 11 * view.Slice(3, 0).BinarySearch<int, int>(x);
        for (int i = 0; i < keys.Length; ++i) value = unchecked(value * 31 + keys[i] * 13 + items[i]);
        return value;
    }

    public static int DuplicateKeys(int x)
    {
        Span<int> keys = new int[53];
        Span<int> items = new int[53];
        for (int i = 0; i < keys.Length; ++i)
        {
            keys[i] = unchecked(x * i + 3) & 7;
            items[i] = i;
        }
        keys.Sort<int, int>(items);
        int value = keys.BinarySearch<int, int>(3);
        for (int i = 0; i < keys.Length; ++i) value = unchecked(value * 31 + keys[i] * 13 + items[i]);
        return value;
    }

    public static int OrderedRejections(int x)
    {
        Span<int> keys = Data(x);
        Span<int> items = Data(0);
        ReadOnlySpan<int> view = keys;
        int mask = 0;
        try { keys.Sort<int, int>(items.Slice(1)); }
        catch (ArgumentException) { mask |= 1; }
        try { keys.Sort<int>((Comparison<int>)null); }
        catch (ArgumentNullException) { mask |= 2; }
        try { keys.Sort<int, int>(items.Slice(1), (Comparison<int>)null); }
        catch (ArgumentNullException) { mask |= 4; }
        try { view.BinarySearch<int>(null); }
        catch (ArgumentNullException) { mask |= 8; }
        return unchecked(mask + 17 * keys[0] + 19 * keys[6]);
    }

    public static int WrappedRange(int x)
    {
        ReadOnlySpan<int> a = Data(x);
        return 3 * a.IndexOfAnyInRange(1, -1) + 5 * a.LastIndexOfAnyInRange(1, -1)
            + 7 * a.IndexOfAnyExceptInRange(1, -1) + 11 * a.LastIndexOfAnyExceptInRange(1, -1)
            + 13 * a.IndexOfAnyInRange(int.MaxValue, int.MinValue)
            + 17 * a.LastIndexOfAnyExceptInRange(int.MaxValue, int.MinValue);
    }

    public static int Rejections(int x)
    {
        int[] a = Data(x);
        int mask = 0;
        try { a.AsSpan(-1); }
        catch (ArgumentOutOfRangeException) { mask |= 1; }
        Span<int> full = a;
        try { full.CopyTo(full.Slice(1)); }
        catch (ArgumentException) { mask |= 2; }
        ReadOnlySpan<int> part = full.Slice(0, 4);
        try { part.Replace(full.Slice(1), x, ~x); }
        catch (ArgumentException) { mask |= 4; }
        return unchecked(mask + 13 * full[1] + full[4] + 7 * full[0]);
    }
}
