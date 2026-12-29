using System;

// FieldRVA is owned by the module. Span lengths must not include alignment
// padding or the extra terminator emitted for UTF-8 literals.
public static class StaticByteSpan27Cases
{
    public static int One(int x)
    {
        ReadOnlySpan<byte> bytes = new byte[] { 255 };
        return bytes[x & 0] + x;
    }

    public static int Two(int x)
    {
        ReadOnlySpan<byte> bytes = new byte[] { 0, 182 };
        return bytes[x & 1] + bytes.Length;
    }

    public static int Three(int x)
    {
        ReadOnlySpan<byte> bytes = new byte[] { 15, 9, 237 };
        return bytes.Slice(1)[x & 1] ^ bytes.Length;
    }

    public static int Four(int x)
    {
        ReadOnlySpan<byte> bytes = new byte[] { 0, 128, 255, 64 };
        return bytes[x & 3] | bytes.Length << 8;
    }

    public static int Eight(int x)
    {
        ReadOnlySpan<byte> bytes = new byte[] { 255, 252, 41, 3, 78, 0, 122, 214 };
        return bytes[x & 7] ^ bytes[3] ^ bytes.Length;
    }

    public static int Long(int x)
    {
        ReadOnlySpan<byte> bytes = new byte[] { 0, 33, 52, 99, 3, 0, 187, 255, 81, 14, 226 };
        return bytes.Slice(1, 10).Slice(2)[x & 7];
    }

    public static int Copy(int x)
    {
        ReadOnlySpan<byte> bytes = new byte[] { 3, 5, 7, 12, 14 };
        byte[] copy = bytes.ToArray();
        copy[x & 3] ^= 255;
        return bytes[x & 3] * 256 + copy[x & 3];
    }

    public static int Utf8(int x)
    {
        ReadOnlySpan<byte> bytes = "A\0\u03c0Z"u8;
        return bytes.Length * 256 + bytes[x & 3];
    }

    public static int Bounds(int x)
    {
        ReadOnlySpan<byte> bytes = "abc"u8;
        try { return bytes[x]; }
        catch (IndexOutOfRangeException) { return x ^ -19; }
    }
}
