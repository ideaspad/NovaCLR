using System;
using System.Buffers;

public static class MemoryViewCases
{
    private static int[] Data(int x)
    {
        int[] a = new int[7];
        a[0] = x;
        a[1] = 2;
        a[2] = 3;
        a[3] = 4;
        a[4] = 5;
        a[5] = 2;
        a[6] = x;
        return a;
    }

    public static int ArrayBindings(int x)
    {
        int[] a = Data(x);
        Memory<int> all = new Memory<int>(a);
        Memory<int> part = new Memory<int>(a, 2, 3);
        ReadOnlyMemory<int> immutable = new ReadOnlyMemory<int>(a);
        ReadOnlyMemory<int> window = new ReadOnlyMemory<int>(a, 2, 3);
        Memory<int> implicitArray = a;
        ReadOnlyMemory<int> implicitRead = a;
        ReadOnlyMemory<int> converted = part;
        if (!all.Equals(implicitArray) || !immutable.Equals(implicitRead) || !window.Equals(converted)) return -1;
        if (all.Equals(new Memory<int>(Data(x))) || window.Equals(immutable)) return -2;
        part.Span[1] = ~x;
        return unchecked(3 * a[3] + 5 * converted.Span[1] + 7 * immutable.Span[3]
            + 11 * part.Length + 13 * window.Length + implicitArray.Span[3]);
    }

    public static int ArrayExtensions(int x)
    {
        int[] a = Data(x);
        Memory<int> whole = a.AsMemory();
        Memory<int> tail = a.AsMemory(2);
        Memory<int> part = a.AsMemory(2, 4);
        Memory<int> indexed = a.AsMemory(^5);
        Memory<int> ranged = a.AsMemory(2..^1);
        if (!tail.Equals(indexed) || !part.Equals(ranged)) return -1;
        part.Span[2] ^= x;
        return unchecked(whole.Span[4] + 3 * indexed.Span[2] + 5 * ranged.Span[2]
            + 7 * a[4] + 11 * part.Length + 13 * tail.Length);
    }

    public static int SegmentExtensions(int x)
    {
        var a = Data(x);
        var segment = new ArraySegment<int>(a, 1, 5);
        Memory<int> write = segment;
        ReadOnlyMemory<int> read = segment;
        Memory<int> all = segment.AsMemory();
        Memory<int> tail = segment.AsMemory(1);
        Memory<int> middle = segment.AsMemory(1, 2);
        if (!write.Equals(all) || !read.Equals(a.AsMemory(1, 5))) return -1;
        middle.Span[1] ^= x;
        return unchecked(a[3] + 3 * read.Span[2] + 5 * tail.Span[1] + 7 * write.Span[2]
            + 11 * tail.Length + 13 * middle.Length);
    }

    public static int OverlappingCopies(int x)
    {
        Memory<int> write = Data(x);
        ReadOnlyMemory<int> read = write;
        write.Slice(0, 5).CopyTo(write.Slice(2));
        int[] snapshot = write.ToArray();
        read.Slice(2).CopyTo(write);
        if (write.TryCopyTo(write.Slice(1)) || read.TryCopyTo(write.Slice(1))) return -1;
        int[] copy = read.ToArray();
        if (!read.Slice(0, 4).TryCopyTo(write.Slice(3))) return -2;
        if (!write.Slice(2, 5).TryCopyTo(write)) return -3;
        int first = write.Span[0];
        Data(~x).CopyTo(write);
        return unchecked(snapshot[2] + 3 * snapshot[6] + 5 * copy[4] + 7 * copy[3]
            + 11 * read.Span[0] + 13 * first + 17 * read.Span[6]);
    }

    public static int ViewRoots(int x)
    {
        // The creating frame has returned. The two views are the only
        // remaining owners of their distinct backing arrays.
        Memory<int> write = Data(x).AsMemory(1, 5);
        ReadOnlyMemory<int> read = Data(~x).AsMemory(2, 5);
        GC.Collect();
        write.Span[2] ^= x;
        GC.Collect();
        return unchecked(write.Span[2] + 13 * read.Span[4] + 17 * read.Span[0]);
    }

    public static int CopyIntervals(int x)
    {
        Memory<int> memory = new int[9];
        Span<int> span = memory.Span;
        int result = 0;
        // All 385 equal-length pairs of slices, including zero-length ones.
        for (int length = 0; length <= 9; ++length)
        {
            for (int start = 0; start <= 9 - length; ++start)
            {
                for (int target = 0; target <= 9 - length; ++target)
                {
                    if (length > 0) span[start] = unchecked(x + 7 * start + target);
                    memory.Slice(start, length).CopyTo(memory.Slice(target, length));
                    result = unchecked(result * 31 + span[2] + 3 * span[4] + 5 * span[6]);
                }
            }
        }
        return result;
    }

    public static int TrimViews(int x)
    {
        Memory<int> all = Data(x);
        ReadOnlyMemory<int> read = all;
        ReadOnlySpan<int> values = all.Span.Slice(0, 2);
        int score = all.Trim(x).Length + 3 * all.TrimStart(x).Length + 5 * all.TrimEnd(x).Length
            + 7 * read.Trim(x).Length + 11 * read.TrimStart(x).Length + 13 * read.TrimEnd(x).Length
            + 17 * all.Trim(values).Length + 19 * all.TrimStart(values).Length + 23 * all.TrimEnd(values).Length
            + 29 * read.Trim(values).Length + 31 * read.TrimStart(values).Length + 37 * read.TrimEnd(values).Length;
        all.Trim(values).Span[0] = ~x;
        return unchecked(score + 41 * read.Span[2]);
    }

    public static int EmptyViews(int x)
    {
        Memory<int> m = default;
        ReadOnlyMemory<int> r = default;
        int[] missing = null;
        ArraySegment<int> segment = default;
        if (!m.IsEmpty || !r.IsEmpty || !m.Equals(Memory<int>.Empty) || !r.Equals(ReadOnlyMemory<int>.Empty)) return -1;
        if (!missing.AsMemory(0..0).IsEmpty || !segment.AsMemory(0).IsEmpty) return -2;
        if (!missing.AsMemory(Index.Start).IsEmpty || !new Memory<int>(null, 0, 0).IsEmpty) return -3;
        if (m.Equals(new Memory<int>(new int[0])) || r.Equals(new ReadOnlyMemory<int>(new int[0]))) return -4;
        if (m.ToArray() != Array.Empty<int>() || r.ToArray() != Array.Empty<int>()) return -5;
        missing.CopyTo(m);
        return x ^ (r.TryCopyTo(m) ? 7 : 0);
    }

    public static int InvalidViews(int x)
    {
        int[] a = Data(x);
        int[] missing = null;
        var segment = new ArraySegment<int>(a, 1, 3);
        Memory<int> target = segment;
        ReadOnlyMemory<int> source = a;
        int errors = 0;
        try { a.AsMemory(-1); }
        catch (ArgumentOutOfRangeException) { errors |= 1; }
        try { segment.AsMemory(1, 3); }
        catch (ArgumentOutOfRangeException) { errors |= 2; }
        try { missing.AsMemory(Index.End); }
        catch (ArgumentNullException) { errors |= 4; }
        try { missing.AsMemory(..); }
        catch (ArgumentNullException) { errors |= 8; }
        try { new Memory<int>(a, 1, int.MaxValue); }
        catch (ArgumentOutOfRangeException) { errors |= 16; }
        try { new ReadOnlyMemory<int>(null, 0, 1); }
        catch (ArgumentOutOfRangeException) { errors |= 32; }
        try { target.Slice(3, 1); }
        catch (ArgumentOutOfRangeException) { errors |= 64; }
        try { source.Slice(-1); }
        catch (ArgumentOutOfRangeException) { errors |= 128; }
        try { source.CopyTo(target); }
        catch (ArgumentException) { errors |= 256; }
        return errors ^ x ^ target.Span[0] ^ target.Span[2];
    }

    public static int Overrides(int x)
    {
        Memory<int> m = Data(x).AsMemory(1, 5);
        ReadOnlyMemory<int> r = m;
        int hash = m.GetHashCode();
        m.Span[1] = x;
        if (hash != r.GetHashCode() || hash != m.GetHashCode()) return -1;
        if (m.Equals((object)null) || r.Equals((object)null)) return -2;
        if (m.ToString() != "System.Memory<Int32>[5]") return -3;
        if (r.ToString() != "System.ReadOnlyMemory<Int32>[5]") return -4;
        return r.Span[1] ^ Memory<int>.Empty.GetHashCode() ^ ReadOnlyMemory<int>.Empty.GetHashCode();
    }

    // Error paths only. No non-null SearchValues<int> instance is bound.
    // A short destination or partial overlap has priority over a null set.
    public static int ReplaceArgumentErrors(int x)
    {
        Memory<int> m = Data(x);
        ReadOnlyMemory<int> source = m.Slice(0, 5);
        Memory<int> target = Data(0);
        target.Span.Fill(97);
        int errors = 0;
        try { m.Span.ReplaceAny((SearchValues<int>)null, 23); }
        catch (ArgumentNullException) { errors |= 1; }
        try { Memory<int>.Empty.Span.ReplaceAnyExcept((SearchValues<int>)null, x); }
        catch (ArgumentNullException) { errors |= 2; }
        try { source.Span.ReplaceAny(target.Span, (SearchValues<int>)null, 29); }
        catch (ArgumentNullException) { errors |= 4; }
        if (!source.Span.SequenceEqual(target.Span.Slice(0, 5)) || target.Span[5] != 97) return -3;
        try { source.Span.ReplaceAnyExcept(m.Span, (SearchValues<int>)null, 31); }
        catch (ArgumentNullException) { errors |= 8; }
        try { source.Span.ReplaceAny(m.Span.Slice(1), (SearchValues<int>)null, 37); }
        catch (ArgumentNullException) { return -1; }
        catch (ArgumentException) { errors |= 16; }
        try { source.Span.ReplaceAnyExcept(target.Span.Slice(3), (SearchValues<int>)null, 41); }
        catch (ArgumentNullException) { return -2; }
        catch (ArgumentException) { errors |= 32; }
        return errors ^ m.Span[0] ^ target.Span[6];
    }
}
