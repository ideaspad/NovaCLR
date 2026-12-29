using System;

public static class ByteSpan19Cases
{
    public static int Aliasing(int x)
    {
        byte[] data = new byte[7];
        Span<byte> all = data;
        Span<byte> slice = all.Slice(1, 5).Slice(1, 3);
        ReadOnlySpan<byte> view = slice;
        all[1] = 127;
        all[5] = 255;
        slice[0] = unchecked((byte)x);
        slice[2] = unchecked((byte)~x);
        slice[0] ^= slice[2];
        data[3] = 128;
        return view[0] ^ (view[1] << 8) ^ (view[2] << 16) ^ (data[1] << 24) ^ data[5];
    }

    private static int Collect(int value)
    {
        GC.Collect();
        return value;
    }

    public static int LiveAddress(int x)
    {
        Span<byte> target = new byte[4];
        target[2] = unchecked((byte)Collect(x));
        target[2] += unchecked((byte)Collect(~x));
        ReadOnlySpan<byte> source = target;
        return source.Slice(2)[0] ^ x;
    }

    public static int Bounds(int x)
    {
        Span<byte> all = new byte[6];
        Span<byte> middle = all.Slice(2, 2);
        ReadOnlySpan<byte> read = middle;
        int flags = 0;
        try { middle[-1] = 1; }
        catch (IndexOutOfRangeException) { flags |= 1; }
        try { middle[2] = 2; }
        catch (IndexOutOfRangeException) { flags |= 2; }
        try { flags |= read[-1]; }
        catch (IndexOutOfRangeException) { flags |= 4; }
        try { flags |= read.Slice(2)[0]; }
        catch (IndexOutOfRangeException) { flags |= 8; }
        ReadOnlySpan<byte> empty = default;
        try { flags |= empty[0]; }
        catch (IndexOutOfRangeException) { flags |= 16; }
        return x ^ flags ^ (all[1] << 8) ^ (all[4] << 16);
    }
}
