using System;

public static class ByteSpan20Cases
{
    public static int Slice(int x)
    {
        byte[] a = new byte[10];
        Span<byte> middle = a.AsSpan(2, 6);
        middle.Fill(unchecked((byte)x));
        a.AsSpan(3..^3).Clear();
        Span<byte> tail = a.AsSpan(^3);
        tail[1] = 255;
        byte[] snapshot = middle.ToArray();
        middle[0] = 128;
        return snapshot[0] ^ (a[2] << 8) ^ (a[3] << 16) ^ (tail[0] << 24) ^ tail[1];
    }

    public static int Copy(int x)
    {
        Span<byte> all = new byte[9];
        for (int i = 0; i < all.Length; ++i) all[i] = unchecked((byte)(x + i));
        ReadOnlySpan<byte> source = all.Slice(1, 5);
        Span<byte> dest = all.Slice(3, 5);
        if (!source.Overlaps(dest, out int forward) || !dest.Overlaps(source, out int backward)) return -1;
        if (source.TryCopyTo(dest.Slice(1))) return -2;
        source.CopyTo(dest);
        int result = forward + 31 * backward;
        for (int i = 0; i < all.Length; ++i) result = unchecked(result * 31 + all[i]);
        dest.CopyTo(all);
        return result ^ all[0] ^ (all[4] << 8);
    }

    public static int Compare(int x)
    {
        Span<byte> a = new byte[8];
        Span<byte> b = new byte[8];
        a.Fill(255);
        a.CopyTo(b);
        b[3] = unchecked((byte)x);
        ReadOnlySpan<byte> left = a, right = b;
        int result = left.SequenceCompareTo(right);
        result += 257 * left.SequenceCompareTo(left.Slice(3));
        result += 12345 * left.CommonPrefixLength(right);
        if (left.SequenceEqual(right)) result ^= 1;
        if (left.StartsWith(right.Slice(0, 3))) result ^= 2;
        if (left.EndsWith(right.Slice(1))) result ^= 4;
        return result;
    }

    public static int SetSearch(int x)
    {
        Span<byte> data = new byte[13];
        for (int i = 0; i < data.Length; ++i) data[i] = unchecked((byte)(i * 31 + x));
        ReadOnlySpan<byte> view = data;
        ReadOnlySpan<byte> set = data.Slice(3, 3);
        int result = view.IndexOfAny(set) + 16 * view.LastIndexOfAny(set);
        if (view.ContainsAny((byte)0, (byte)255, (byte)31)) result ^= 256;
        if (view.ContainsAnyExcept((byte)1, (byte)2)) result ^= 512;
        result ^= view.CountAny(set) << 10;
        result ^= view.IndexOfAnyExcept(set) << 14;
        return result ^ (view.LastIndexOfAnyExcept((byte)0) << 18);
    }

    public static int Range(int x)
    {
        byte[] buffer = new byte[32];
        for (int i = 0; i < buffer.Length; ++i) buffer[i] = unchecked((byte)(x + i * 11));
        ReadOnlySpan<byte> view = buffer;
        int result = view.IndexOfAnyInRange((byte)128, (byte)239);
        result ^= view.LastIndexOfAnyExceptInRange((byte)7, (byte)245) << 6;
        result ^= view.IndexOfAnyInRange((byte)245, (byte)7) << 12;
        if (view.ContainsAnyExceptInRange((byte)128, (byte)254)) result ^= 1 << 21;
        if (view.ContainsAnyInRange((byte)200, (byte)255)) result ^= 1 << 22;
        return result;
    }

    public static int Pattern(int x)
    {
        Span<byte> data = new byte[13];
        data.Fill(200);
        data[4] = unchecked((byte)x);
        data[8] = unchecked((byte)x);
        ReadOnlySpan<byte> source = data;
        ReadOnlySpan<byte> pattern = source.Slice(3, 3);
        int result = source.IndexOf(pattern) + 31 * source.LastIndexOf(pattern) + 97 * source.Count(pattern);
        result += 257 * source.Trim((byte)200).Length;
        result += 377 * source.TrimStart((byte)200).Length;
        return result ^ source.TrimEnd((byte)200).Length;
    }

    public static int Sort(int x)
    {
        Span<byte> data = new byte[21];
        Span<byte> keys = new byte[21];
        for (int i = 0; i < data.Length; ++i)
        {
            data[i] = unchecked((byte)(x + 31 * i));
            keys[i] = (byte)(20 - i);
        }
        keys.Sort(data);
        int result = data[3] ^ (data[12] << 8);
        data.Reverse();
        data.Sort();
        ReadOnlySpan<byte> view = data;
        return result ^ (view.BinarySearch((byte)128) << 16) ^ view.BinarySearch(view[3]);
    }

    public static int Replace(int x)
    {
        Span<byte> data = new byte[10];
        data.Fill(127);
        data[1] = unchecked((byte)x);
        Span<byte> left = data.Slice(0, 5);
        Span<byte> right = data.Slice(5);
        if (left.Overlaps(right)) return -1;
        left.Replace((byte)127, (byte)255);
        ReadOnlySpan<byte> source = left;
        source.Replace(right, (byte)255, (byte)200);
        int total = source.Count((byte)255);
        if (source.Contains((byte)0)) total |= 1 << 4;
        return total ^ (right[0] << 8) ^ (right[1] << 16) ^ (right[4] << 24);
    }

    public static int Errors(int x)
    {
        int flags = 0;
        byte[] data = new byte[8];
        Span<byte> writable = data.AsSpan();
        ReadOnlySpan<byte> view = writable;
        try { data.AsSpan(9); }
        catch (ArgumentOutOfRangeException) { flags |= 1; }
        try { view.CopyTo(writable.Slice(1)); }
        catch (ArgumentException) { flags |= 2; }
        try { view.Slice(0, 6).Replace(writable.Slice(1), (byte)0, (byte)1); }
        catch (ArgumentException) { flags |= 4; }
        if (writable.Slice(0, 0) == data.AsSpan(0, 0)) flags |= 8;
        if (view.Slice(0, 0) != ReadOnlySpan<byte>.Empty) flags |= 16;
        return x ^ flags;
    }

    public static int Comparers(int x)
    {
        Span<byte> data = new byte[12];
        data.Fill(254);
        data[10] = unchecked((byte)x);
        ReadOnlySpan<byte> source = data;
        ReadOnlySpan<byte> prefix = source.Slice(0, 4);
        int result = source.Count((byte)254, null) + 31 * source.Count(prefix, null);
        result += 127 * source.CommonPrefixLength(prefix, null);
        if (prefix.SequenceEqual(source.Slice(4, 4), null)) result ^= 32;
        if (source.StartsWith(prefix, null)) result ^= 64;
        return result ^ source.IndexOfAnyExcept((byte)254, null);
    }

    public static int ArrayCopy(int x)
    {
        byte[] data = new byte[6];
        data[2] = 255;
        data[4] = unchecked((byte)x);
        Span<byte> output = new byte[10];
        output.Fill(128);
        data.CopyTo(output.Slice(2));
        ReadOnlySpan<byte> slice = output.Slice(2, data.Length);
        byte[] copy = slice.ToArray();
        output.Clear();
        return copy[2] ^ (copy[4] << 8) ^ (output[6] << 16) ^ (copy.Length << 24);
    }
}
