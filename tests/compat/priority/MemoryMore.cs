using System;
using System.Collections.Generic;

public static class MemoryMoreCases
{
    public static int StringViews(int x)
    {
        string source = (x & 1) == 0 ? "a\ud83d\ude00\0yz" : "a\ud801\0x\udc01z";
        ReadOnlyMemory<char> text = source.AsMemory();
        if (!object.ReferenceEquals(source, text.ToString())) return -1;
        ReadOnlyMemory<char> tail = source.AsMemory(2);
        ReadOnlyMemory<char> part = source.AsMemory(1, 4);
        if (!source.AsMemory(^4).Equals(tail) || !source.AsMemory(1..^1).Equals(part)) return -2;
        if (part.ToString() != source.Substring(1, 4)) return -3;
        if (part.GetHashCode() != text.Slice(1, 4).GetHashCode()) return -4;
        return part.Span[0] + 3 * part.Span[1] + 5 * tail.Span[2] + 7 * tail.Length;
    }

    public static int WhiteSpace(int x)
    {
        string source = x < 0 ? "\u00a0\u2003\0b \r\n" : "\t abc\u3000";
        ReadOnlyMemory<char> text = source.AsMemory();
        Memory<char> buffer = text.ToArray();
        Memory<char> middle = buffer.Trim();
        ReadOnlyMemory<char> trimmed = text.Trim();
        if (trimmed.ToString() != source.Trim() || middle.ToString() != trimmed.ToString()) return -1;
        middle.Span[0] = 'X';
        return 3 * text.TrimStart().Length + 5 * text.TrimEnd().Length
            + 7 * buffer.TrimStart().Length + 11 * buffer.TrimEnd().Length
            + 13 * trimmed.Span[0] + 17 * buffer.Span[2];
    }

    public static int ArrayViews(int x)
    {
        char[] array = new char[8];
        Memory<char> whole = array.AsMemory();
        Memory<char> offset = array.AsMemory(1);
        Memory<char> part = array.AsMemory(1, 5);
        Memory<char> window = new Memory<char>(array, 1, 5);
        ReadOnlyMemory<char> view = new ReadOnlyMemory<char>(array, 1, 5);
        if (!part.Equals(window) || !part.Equals(array.AsMemory(1..^2))) return -1;
        if (!offset.Equals(array.AsMemory(^7))) return -2;
        ReadOnlyMemory<char> copy = part;
        if (!copy.Equals(view)) return -3;
        "abcde".AsMemory().CopyTo(window);
        whole.Span[2] = (char)x;
        char[] chars = part.ToArray();
        Memory<char> destination = new Memory<char>(new char[5]);
        chars.CopyTo(destination);
        if (destination.Equals(part) || destination.ToString() != part.ToString()) return -4;
        return 3 * offset.Span[1] + 5 * view.Span[1] + 7 * destination.Span[1] + 11 * whole.Span[5];
    }

    public static int Move(int x)
    {
        Memory<char> data = "abcdefg".AsMemory().ToArray();
        data.Span[3] = (char)x;
        ReadOnlyMemory<char> source = data;
        data.Slice(0, 5).CopyTo(data.Slice(2));
        if (source.TryCopyTo(data.Slice(1)) || data.TryCopyTo(data.Slice(1))) return -1;
        if (!source.Slice(2).TryCopyTo(data)) return -2;
        if (!data.Slice(0, 3).TryCopyTo(data.Slice(1))) return -3;
        return source.Span[1] + 3 * source.Span[3] + 5 * source.Span[5] + 7 * source.Span[6];
    }

    public static int Invalid(int x)
    {
        string none = null;
        int errors = 0;
        if (!none.AsMemory(Index.Start).IsEmpty || !none.AsMemory(0..0).IsEmpty) return -1;
        if (!Memory<char>.Empty.IsEmpty || !ReadOnlyMemory<char>.Empty.IsEmpty) return -2;
        try { none.AsMemory(Index.End); }
        catch (ArgumentNullException) { errors |= 1; }
        try { none.AsMemory(..); }
        catch (ArgumentNullException) { errors |= 2; }
        try { none.AsMemory(1); }
        catch (ArgumentOutOfRangeException) { errors |= 4; }
        try { "x".AsMemory(0, int.MaxValue); }
        catch (ArgumentOutOfRangeException) { errors |= 8; }
        try { "x".AsMemory().CopyTo(Memory<char>.Empty); }
        catch (ArgumentException) { errors |= 16; }
        try { "x".AsMemory(1..0); }
        catch (ArgumentOutOfRangeException) { errors |= 32; }
        return errors ^ x;
    }

    public static int EmptyIdentity(int x)
    {
        string spaces = "   ";
        ReadOnlyMemory<char> text = spaces.AsMemory();
        if (!text.Trim().Equals(text.Slice(3))) return -1;
        if (!text.TrimEnd().Equals(text.Slice(0, 0))) return -2;
        if (!text.TrimStart().Equals(text.Slice(3))) return -3;
        char[] empty = Memory<char>.Empty.ToArray();
        if (empty != text.Slice(1, 0).ToArray() || empty != ReadOnlyMemory<char>.Empty.ToArray()) return -4;
        if (empty != "".ToCharArray()) return -5;
        return x ^ 87;
    }

    public static int OrderedViews(int x)
    {
        Span<int> keys = new int[5];
        keys[0] = 9;
        keys[1] = 4;
        keys[2] = -7;
        keys[3] = x;
        keys[4] = 4;
        Span<int> items = stackalloc int[5];
        for (int i = 0; i < items.Length; ++i) items[i] = i;
        keys.Sort<int, int, IComparer<int>>(items, Comparer<int>.Default);
        ReadOnlySpan<int> view = keys;
        int found = view.BinarySearch<int, IComparer<int>>(x, Comparer<int>.Default);
        int absent = view.BinarySearch<int, IComparer<int>>(5, Comparer<int>.Default);
        items.Sort<int, IComparer<int>>(Comparer<int>.Default);
        int result = keys[0] + 3 * keys[4] + 7 * found + 11 * absent + 13 * items[0] + 17 * items[4];
        keys.Reverse();
        keys.Sort<int, IComparer<int>>((IComparer<int>)null);
        keys.Sort<int, int, IComparer<int>>(items, null);
        return unchecked(result + 19 * keys[0] + 23 * keys[3]);
    }

    public static int NullComparer(int x)
    {
        ReadOnlySpan<int> keys = new int[3];
        try { return keys.BinarySearch<int, IComparer<int>>(x, null); }
        catch (ArgumentNullException) { return x ^ 71; }
    }
}
