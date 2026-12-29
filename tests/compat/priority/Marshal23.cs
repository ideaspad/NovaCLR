using System;
using System.Runtime.InteropServices;

public static class Marshal23Cases
{
    public static int PrimitiveSizes(int x)
    {
        int size = Marshal.SizeOf<bool>() + 7 * Marshal.SizeOf<char>() + 13 * Marshal.SizeOf<byte>();
        size += 17 * Marshal.SizeOf<sbyte>() + 23 * Marshal.SizeOf<short>() + 37 * Marshal.SizeOf<ushort>();
        size += 41 * Marshal.SizeOf<int>() + 47 * Marshal.SizeOf<uint>() + 53 * Marshal.SizeOf<long>();
        return x ^ (size + 59 * Marshal.SizeOf<ulong>() + 61 * Marshal.SizeOf<float>() + 67 * Marshal.SizeOf<double>());
    }

    public static int ValueSizes(int x)
    {
        int size = Marshal.SizeOf(x) * 5 + Marshal.SizeOf((short)x) * 7 + Marshal.SizeOf(x != 0) * 11;
        size += Marshal.SizeOf((double)x) * 13 + Marshal.SizeOf((long)x) * 17 + Marshal.SizeOf((float)x) * 19;
        return x ^ (size + Marshal.SizeOf((char)x) * 23);
    }

    public static int ReadUnaligned(int x)
    {
        byte[] bytes = new byte[10];
        for (int i = 0; i < bytes.Length; i++) bytes[i] = (byte)(x + i * 67);
        ReadOnlySpan<byte> span = bytes;
        var source = span.Slice(1);
        int a = MemoryMarshal.Read<int>(source) ^ MemoryMarshal.Read<short>(source);
        long b = MemoryMarshal.Read<long>(source);
        return a ^ (int)(b >> 32) ^ MemoryMarshal.Read<sbyte>(source) ^ MemoryMarshal.Read<byte>(source);
    }

    public static int WriteUnaligned(int x)
    {
        byte[] bytes = new byte[11];
        Span<byte> span = bytes;
        MemoryMarshal.Write(span.Slice(1), in x);
        int shifted = (x << 4) ^ 0x12345678;
        MemoryMarshal.Write(span.Slice(3), in shifted);
        int hash = 17;
        for (int i = 0; i < bytes.Length; i++) hash = unchecked(hash * 31 + bytes[i]);
        return hash;
    }

    public static int ShortRead(int x)
    {
        byte[] bytes = new byte[3];
        try { return MemoryMarshal.Read<int>(bytes); }
        catch (ArgumentOutOfRangeException) { return x ^ 37; }
    }

    public static int ShortWrite(int x)
    {
        byte[] bytes = new byte[3];
        bytes[1] = 223;
        try { MemoryMarshal.Write(bytes, in x); }
        catch (ArgumentOutOfRangeException) { return bytes[1] ^ x; }
        return -1;
    }

    public static int TryInteger(int x)
    {
        byte[] bytes = new byte[x < 0 ? 7 : 8];
        bytes[0] = 91;
        long wide = ((long)x << 36) ^ (uint)x ^ 0x11223344;
        bool written = MemoryMarshal.TryWrite(bytes, in wide);
        long value = 12345;
        bool read = MemoryMarshal.TryRead(bytes, out value);
        if (written != read) return -1;
        return (read ? 789 : 123) ^ bytes[0] ^ (int)value ^ (int)(value >> 32);
    }

    public static int TryFloating(int x)
    {
        byte[] bytes = new byte[x == 0 ? 1 : 8];
        double number = x * 0.5 + 1.25;
        bool written = MemoryMarshal.TryWrite(bytes, in number);
        bool read = MemoryMarshal.TryRead(bytes, out double output);
        return (written ? 41 : 0) + (read ? 43 : 0) + (int)output + bytes[0] + bytes[bytes.Length - 1];
    }

    public static int ByteViews(int x)
    {
        byte[] bytes = new byte[12];
        Span<byte> mutable = bytes;
        ReadOnlySpan<byte> original = bytes;
        Span<byte> target = MemoryMarshal.AsBytes(mutable.Slice(3, 6));
        ReadOnlySpan<byte> source = MemoryMarshal.AsBytes(original.Slice(3, 4));
        MemoryMarshal.Write(target, in x);
        return MemoryMarshal.Read<int>(source) ^ bytes[3] ^ (target.Length << 8) ^ source.Length;
    }
}
