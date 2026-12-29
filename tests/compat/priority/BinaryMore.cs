using System;
using System.Runtime.InteropServices;
using B = System.Buffers.Binary.BinaryPrimitives;

public static class BinaryMoreCases
{
    public static int ReverseInt32Overlap(int x)
    {
        var data = new int[6];
        for (int i = 0; i < data.Length; ++i) data[i] = unchecked(x + i * 0x1234567);
        ReadOnlySpan<int> source = data;
        Span<int> destination = data;
        int start = x < 0 ? 1 : 0;
        B.ReverseEndianness(source.Slice(start, 5), destination.Slice(x == 0 ? 0 : 1 - start, 5));
        int hash = 0;
        for (int i = 0; i < data.Length; ++i) hash = unchecked(hash * 31 + data[i]);
        return hash;
    }

    public static int ReverseTooShort(int x)
    {
        var destination = new int[1];
        destination[0] = x;
        try { B.ReverseEndianness(new int[2], destination); }
        catch (ArgumentException) { return destination[0] ^ 31; }
        return 0;
    }

    public static int ReverseCastOverlap(int x)
    {
        var data = new byte[35];
        for (int i = 0; i < data.Length; ++i) data[i] = (byte)(i * 7 + x);
        ReadOnlySpan<byte> source = data;
        Span<byte> destination = data;
        int offset = x < 0 ? 8 : 0;
        B.ReverseEndianness(MemoryMarshal.Cast<byte, long>(source.Slice(offset + 1, 24)),
            MemoryMarshal.Cast<byte, long>(destination.Slice(9 - offset, 24)));
        int hash = 0;
        for (int i = 0; i < data.Length; ++i) hash = unchecked(hash * 31 + data[i]);
        return hash;
    }

    public static int ReverseShortCast(int x)
    {
        var data = new byte[9];
        data[0] = (byte)x;
        try
        {
            B.ReverseEndianness(MemoryMarshal.Cast<byte, ulong>((ReadOnlySpan<byte>)data),
                MemoryMarshal.Cast<byte, ulong>((Span<byte>)new byte[7]));
        }
        catch (ArgumentException) { return data[0] + 1; }
        return 0;
    }

    public static int ReverseMisaligned(int x)
    {
        var data = new byte[40];
        data[4] = (byte)(x + 17);
        ReadOnlySpan<byte> source = data;
        Span<byte> destination = data;
        try
        {
            B.ReverseEndianness(MemoryMarshal.Cast<byte, long>(source.Slice(0, 24)),
                MemoryMarshal.Cast<byte, long>(destination.Slice(1, 24)));
        }
        catch (ArgumentException) { return data[4] + 1; }
        return 0;
    }

    public static int TryInt16(int x)
    {
        var input = new byte[x < 0 ? 1 : 16];
        for (int i = 0; i < input.Length; ++i) input[i] = (byte)(i * 73 + x + 131);
        var output = new byte[32];
        int flags = B.TryReadInt16BigEndian(input, out short a) ? 1 : 0;
        flags |= B.TryReadInt16LittleEndian(input, out short b) ? 2 : 0;
        Span<byte> view = output;
        B.WriteInt16LittleEndian(view, a);
        B.WriteInt16BigEndian(view.Slice(16), b);
        for (int i = 0; i < output.Length; ++i) flags = unchecked(flags * 31 + output[i]);
        return flags;
    }

    public static int TryUInt16(int x)
    {
        var input = new byte[x < 0 ? 1 : 16];
        for (int i = 0; i < input.Length; ++i) input[i] = (byte)(i * 73 + x + 131);
        var output = new byte[32];
        int flags = B.TryReadUInt16BigEndian(input, out ushort a) ? 1 : 0;
        flags |= B.TryReadUInt16LittleEndian(input, out ushort b) ? 2 : 0;
        Span<byte> view = output;
        B.WriteUInt16LittleEndian(view, a);
        B.WriteUInt16BigEndian(view.Slice(16), b);
        for (int i = 0; i < output.Length; ++i) flags = unchecked(flags * 31 + output[i]);
        return flags;
    }

    public static int TryInt64(int x)
    {
        var input = new byte[x < 0 ? 1 : 16];
        for (int i = 0; i < input.Length; ++i) input[i] = (byte)(i * 73 + x + 131);
        var output = new byte[32];
        int flags = B.TryReadInt64BigEndian(input, out long a) ? 1 : 0;
        flags |= B.TryReadInt64LittleEndian(input, out long b) ? 2 : 0;
        Span<byte> view = output;
        B.WriteInt64LittleEndian(view, a);
        B.WriteInt64BigEndian(view.Slice(16), b);
        for (int i = 0; i < output.Length; ++i) flags = unchecked(flags * 31 + output[i]);
        return flags;
    }

    public static int TryUInt64(int x)
    {
        var input = new byte[x < 0 ? 1 : 16];
        for (int i = 0; i < input.Length; ++i) input[i] = (byte)(i * 73 + x + 131);
        var output = new byte[32];
        int flags = B.TryReadUInt64BigEndian(input, out ulong a) ? 1 : 0;
        flags |= B.TryReadUInt64LittleEndian(input, out ulong b) ? 2 : 0;
        Span<byte> view = output;
        B.WriteUInt64LittleEndian(view, a);
        B.WriteUInt64BigEndian(view.Slice(16), b);
        for (int i = 0; i < output.Length; ++i) flags = unchecked(flags * 31 + output[i]);
        return flags;
    }

    public static int TryIntPtr(int x)
    {
        var input = new byte[x < 0 ? 1 : 16];
        for (int i = 0; i < input.Length; ++i) input[i] = (byte)(i * 73 + x + 131);
        var output = new byte[32];
        int flags = B.TryReadIntPtrBigEndian(input, out nint a) ? 1 : 0;
        flags |= B.TryReadIntPtrLittleEndian(input, out nint b) ? 2 : 0;
        Span<byte> view = output;
        B.WriteIntPtrLittleEndian(view, a);
        B.WriteIntPtrBigEndian(view.Slice(16), b);
        for (int i = 0; i < output.Length; ++i) flags = unchecked(flags * 31 + output[i]);
        return flags;
    }

    public static int TryUIntPtr(int x)
    {
        var input = new byte[x < 0 ? 1 : 16];
        for (int i = 0; i < input.Length; ++i) input[i] = (byte)(i * 73 + x + 131);
        var output = new byte[32];
        int flags = B.TryReadUIntPtrBigEndian(input, out nuint a) ? 1 : 0;
        flags |= B.TryReadUIntPtrLittleEndian(input, out nuint b) ? 2 : 0;
        Span<byte> view = output;
        B.WriteUIntPtrLittleEndian(view, a);
        B.WriteUIntPtrBigEndian(view.Slice(16), b);
        for (int i = 0; i < output.Length; ++i) flags = unchecked(flags * 31 + output[i]);
        return flags;
    }

    public static int TrySingle(int x)
    {
        var input = new byte[x < 0 ? 1 : 16];
        for (int i = 0; i < input.Length; ++i) input[i] = (byte)(i * 73 + x + 131);
        var output = new byte[32];
        int flags = B.TryReadSingleBigEndian(input, out float a) ? 1 : 0;
        flags |= B.TryReadSingleLittleEndian(input, out float b) ? 2 : 0;
        Span<byte> view = output;
        B.WriteSingleLittleEndian(view, a);
        B.WriteSingleBigEndian(view.Slice(16), b);
        for (int i = 0; i < output.Length; ++i) flags = unchecked(flags * 31 + output[i]);
        return flags;
    }

    public static int TryDouble(int x)
    {
        var input = new byte[x < 0 ? 1 : 16];
        for (int i = 0; i < input.Length; ++i) input[i] = (byte)(i * 73 + x + 131);
        var output = new byte[32];
        int flags = B.TryReadDoubleBigEndian(input, out double a) ? 1 : 0;
        flags |= B.TryReadDoubleLittleEndian(input, out double b) ? 2 : 0;
        Span<byte> view = output;
        B.WriteDoubleLittleEndian(view, a);
        B.WriteDoubleBigEndian(view.Slice(16), b);
        for (int i = 0; i < output.Length; ++i) flags = unchecked(flags * 31 + output[i]);
        return flags;
    }

    public static int TryHalf(int x)
    {
        var input = new byte[x < 0 ? 1 : 16];
        for (int i = 0; i < input.Length; ++i) input[i] = (byte)(i * 73 + x + 131);
        var output = new byte[32];
        int flags = B.TryReadHalfBigEndian(input, out Half a) ? 1 : 0;
        flags |= B.TryReadHalfLittleEndian(input, out Half b) ? 2 : 0;
        Span<byte> view = output;
        B.WriteHalfLittleEndian(view, a);
        B.WriteHalfBigEndian(view.Slice(16), b);
        for (int i = 0; i < output.Length; ++i) flags = unchecked(flags * 31 + output[i]);
        return flags;
    }

    public static int TryInt128(int x)
    {
        var input = new byte[x < 0 ? 1 : 16];
        for (int i = 0; i < input.Length; ++i) input[i] = (byte)(i * 73 + x + 131);
        var output = new byte[32];
        int flags = B.TryReadInt128BigEndian(input, out Int128 a) ? 1 : 0;
        flags |= B.TryReadInt128LittleEndian(input, out Int128 b) ? 2 : 0;
        Span<byte> view = output;
        B.WriteInt128LittleEndian(view, a);
        B.WriteInt128BigEndian(view.Slice(16), b);
        for (int i = 0; i < output.Length; ++i) flags = unchecked(flags * 31 + output[i]);
        return flags;
    }

    public static int TryUInt128(int x)
    {
        var input = new byte[x < 0 ? 1 : 16];
        for (int i = 0; i < input.Length; ++i) input[i] = (byte)(i * 73 + x + 131);
        var output = new byte[32];
        int flags = B.TryReadUInt128BigEndian(input, out UInt128 a) ? 1 : 0;
        flags |= B.TryReadUInt128LittleEndian(input, out UInt128 b) ? 2 : 0;
        Span<byte> view = output;
        B.WriteUInt128LittleEndian(view, a);
        B.WriteUInt128BigEndian(view.Slice(16), b);
        for (int i = 0; i < output.Length; ++i) flags = unchecked(flags * 31 + output[i]);
        return flags;
    }

    public static int RoundTripHalf(int x)
    {
        var input = new byte[16];
        for (int i = 0; i < input.Length; ++i) input[i] = (byte)(i * 51 + x);
        var a = B.ReadHalfLittleEndian(input);
        var b = B.ReadHalfBigEndian(input);
        var output = new byte[x < 0 ? 1 : 32];
        output[0] = 101;
        Span<byte> span = output;
        int flags = B.TryWriteHalfBigEndian(span, a) ? 1 : 0;
        flags |= B.TryWriteHalfLittleEndian(span.Slice(x < 0 ? 0 : 16), b) ? 2 : 0;
        for (int i = 0; i < output.Length; ++i) flags = unchecked(flags * 31 + output[i]);
        return flags;
    }

    public static int RoundTripInt128(int x)
    {
        var input = new byte[16];
        for (int i = 0; i < input.Length; ++i) input[i] = (byte)(i * 51 + x);
        var a = B.ReadInt128LittleEndian(input);
        var b = B.ReadInt128BigEndian(input);
        var output = new byte[x < 0 ? 1 : 32];
        output[0] = 101;
        Span<byte> span = output;
        int flags = B.TryWriteInt128BigEndian(span, B.ReverseEndianness(a)) ? 1 : 0;
        flags |= B.TryWriteInt128LittleEndian(span.Slice(x < 0 ? 0 : 16), b) ? 2 : 0;
        for (int i = 0; i < output.Length; ++i) flags = unchecked(flags * 31 + output[i]);
        return flags;
    }

    public static int RoundTripUInt128(int x)
    {
        var input = new byte[16];
        for (int i = 0; i < input.Length; ++i) input[i] = (byte)(i * 51 + x);
        var a = B.ReadUInt128LittleEndian(input);
        var b = B.ReadUInt128BigEndian(input);
        var output = new byte[x < 0 ? 1 : 32];
        output[0] = 101;
        Span<byte> span = output;
        int flags = B.TryWriteUInt128BigEndian(span, B.ReverseEndianness(a)) ? 1 : 0;
        flags |= B.TryWriteUInt128LittleEndian(span.Slice(x < 0 ? 0 : 16), b) ? 2 : 0;
        for (int i = 0; i < output.Length; ++i) flags = unchecked(flags * 31 + output[i]);
        return flags;
    }

    public static int ReverseInt16(int x)
    {
        var source = new byte[35];
        var output = new byte[36];
        for (int i = 0; i < source.Length; ++i) source[i] = (byte)(x + 19 * i);
        B.ReverseEndianness(MemoryMarshal.Cast<byte, short>((ReadOnlySpan<byte>)source),
            MemoryMarshal.Cast<byte, short>((Span<byte>)output));
        int hash = 0;
        for (int i = 0; i < output.Length; ++i) hash = unchecked(hash * 31 + output[i]);
        return hash;
    }

    public static int ReverseUInt16(int x)
    {
        var source = new byte[35];
        var output = new byte[36];
        for (int i = 0; i < source.Length; ++i) source[i] = (byte)(x + 19 * i);
        B.ReverseEndianness(MemoryMarshal.Cast<byte, ushort>((ReadOnlySpan<byte>)source),
            MemoryMarshal.Cast<byte, ushort>((Span<byte>)output));
        int hash = 0;
        for (int i = 0; i < output.Length; ++i) hash = unchecked(hash * 31 + output[i]);
        return hash;
    }

    public static int ReverseUInt32(int x)
    {
        var source = new byte[35];
        var output = new byte[36];
        for (int i = 0; i < source.Length; ++i) source[i] = (byte)(x + 19 * i);
        B.ReverseEndianness(MemoryMarshal.Cast<byte, uint>((ReadOnlySpan<byte>)source),
            MemoryMarshal.Cast<byte, uint>((Span<byte>)output));
        int hash = 0;
        for (int i = 0; i < output.Length; ++i) hash = unchecked(hash * 31 + output[i]);
        return hash;
    }

    public static int ReverseInt64(int x)
    {
        var source = new byte[35];
        var output = new byte[36];
        for (int i = 0; i < source.Length; ++i) source[i] = (byte)(x + 19 * i);
        B.ReverseEndianness(MemoryMarshal.Cast<byte, long>((ReadOnlySpan<byte>)source),
            MemoryMarshal.Cast<byte, long>((Span<byte>)output));
        int hash = 0;
        for (int i = 0; i < output.Length; ++i) hash = unchecked(hash * 31 + output[i]);
        return hash;
    }

    public static int ReverseUInt64(int x)
    {
        var source = new byte[35];
        var output = new byte[36];
        for (int i = 0; i < source.Length; ++i) source[i] = (byte)(x + 19 * i);
        B.ReverseEndianness(MemoryMarshal.Cast<byte, ulong>((ReadOnlySpan<byte>)source),
            MemoryMarshal.Cast<byte, ulong>((Span<byte>)output));
        int hash = 0;
        for (int i = 0; i < output.Length; ++i) hash = unchecked(hash * 31 + output[i]);
        return hash;
    }

    public static int ReverseIntPtr(int x)
    {
        var source = new byte[35];
        var output = new byte[36];
        for (int i = 0; i < source.Length; ++i) source[i] = (byte)(x + 19 * i);
        B.ReverseEndianness(MemoryMarshal.Cast<byte, nint>((ReadOnlySpan<byte>)source),
            MemoryMarshal.Cast<byte, nint>((Span<byte>)output));
        int hash = 0;
        for (int i = 0; i < output.Length; ++i) hash = unchecked(hash * 31 + output[i]);
        return hash;
    }

    public static int ReverseUIntPtr(int x)
    {
        var source = new byte[35];
        var output = new byte[36];
        for (int i = 0; i < source.Length; ++i) source[i] = (byte)(x + 19 * i);
        B.ReverseEndianness(MemoryMarshal.Cast<byte, nuint>((ReadOnlySpan<byte>)source),
            MemoryMarshal.Cast<byte, nuint>((Span<byte>)output));
        int hash = 0;
        for (int i = 0; i < output.Length; ++i) hash = unchecked(hash * 31 + output[i]);
        return hash;
    }

    public static int ReverseInt128(int x)
    {
        var source = new byte[35];
        var output = new byte[36];
        for (int i = 0; i < source.Length; ++i) source[i] = (byte)(x + 19 * i);
        B.ReverseEndianness(MemoryMarshal.Cast<byte, Int128>((ReadOnlySpan<byte>)source),
            MemoryMarshal.Cast<byte, Int128>((Span<byte>)output));
        int hash = 0;
        for (int i = 0; i < output.Length; ++i) hash = unchecked(hash * 31 + output[i]);
        return hash;
    }

    public static int ReverseUInt128(int x)
    {
        var source = new byte[35];
        var output = new byte[36];
        for (int i = 0; i < source.Length; ++i) source[i] = (byte)(x + 19 * i);
        B.ReverseEndianness(MemoryMarshal.Cast<byte, UInt128>((ReadOnlySpan<byte>)source),
            MemoryMarshal.Cast<byte, UInt128>((Span<byte>)output));
        int hash = 0;
        for (int i = 0; i < output.Length; ++i) hash = unchecked(hash * 31 + output[i]);
        return hash;
    }
}
