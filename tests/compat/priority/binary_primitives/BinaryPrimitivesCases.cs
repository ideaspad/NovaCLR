using System;
using System.Buffers.Binary;
using System.Reflection;

public static class BinaryPrimitivesCases
{
    public static int ReverseSmall(int x)
    {
        sbyte sb = BinaryPrimitives.ReverseEndianness(unchecked((sbyte)(x - 19)));
        byte b = BinaryPrimitives.ReverseEndianness(unchecked((byte)(x + 73)));
        short s = BinaryPrimitives.ReverseEndianness(unchecked((short)(x - 1234)));
        ushort u = BinaryPrimitives.ReverseEndianness(unchecked((ushort)(x + 0x8123)));
        short sMin = BinaryPrimitives.ReverseEndianness(short.MinValue);
        ushort uMax = BinaryPrimitives.ReverseEndianness(ushort.MaxValue);
        return unchecked(sb * 3 + b * 5 + s * 7 + u * 11 + sMin * 13 + uMax);
    }

    public static int ReverseInt3264(int x)
    {
        int i = BinaryPrimitives.ReverseEndianness(x ^ 0x12345678);
        uint u = BinaryPrimitives.ReverseEndianness(unchecked((uint)x + 0x9ABCDEF0u));
        long l = BinaryPrimitives.ReverseEndianness(((long)x << 29) ^ 0x0123456789ABCDEFL);
        ulong ul = BinaryPrimitives.ReverseEndianness((unchecked((ulong)(uint)x) * 0x1122334455667788UL) ^ 0xFEDCBA9876543210UL);
        return unchecked(i ^ (int)u ^ (int)l ^ (int)(l >> 32) ^ (int)ul ^ (int)(ul >> 32));
    }

    public static int ReverseNativeWide(int x)
    {
        nint ni = BinaryPrimitives.ReverseEndianness((nint)(((long)x << 17) ^ 0x102030405060708L));
        nuint nu = BinaryPrimitives.ReverseEndianness((nuint)(unchecked((ulong)(uint)(x + 41)) * 0x01030507090B0D0FUL));
        Int128 i128 = BinaryPrimitives.ReverseEndianness(new Int128(unchecked((ulong)(long)x ^ 0x1122334455667788UL), unchecked((ulong)(uint)x + 0x99AABBCCDDEEFF00UL)));
        UInt128 u128 = BinaryPrimitives.ReverseEndianness(new UInt128(unchecked((ulong)(uint)(x - 7)), unchecked((ulong)(long)x ^ 0x0F1E2D3C4B5A6978UL)));
        var buf = new byte[32];
        BinaryPrimitives.WriteInt128LittleEndian(buf, i128);
        BinaryPrimitives.WriteUInt128LittleEndian(buf.AsSpan(16), u128);
        int fold = unchecked((int)(long)ni ^ (int)((long)ni >> 32) ^ (int)(ulong)nu ^ (int)((ulong)nu >> 32));
        for (int k = 0; k < buf.Length; ++k) fold = unchecked(fold * 31 + buf[k]);
        return fold;
    }

    public static int Int16Span(int x)
    {
        var buf = new byte[8];
        buf[0] = 0xAA;
        buf[7] = 0x55;
        Span<byte> sub = buf.AsSpan(2, 2);
        short v = unchecked((short)(x * 37 - 456));
        BinaryPrimitives.WriteInt16LittleEndian(sub, v);
        short rle = BinaryPrimitives.ReadInt16LittleEndian(sub);
        short rbe = BinaryPrimitives.ReadInt16BigEndian(sub);
        BinaryPrimitives.WriteInt16BigEndian(sub, v);
        short rbe2 = BinaryPrimitives.ReadInt16BigEndian(sub);
        short rle2 = BinaryPrimitives.ReadInt16LittleEndian(sub);
        short o1 = 1234, o2 = -5678, o3 = 777, o4 = -888;
        int flags = BinaryPrimitives.TryReadInt16LittleEndian(sub, out o1) ? 1 : 0;
        flags |= BinaryPrimitives.TryReadInt16BigEndian(sub, out o2) ? 2 : 0;
        flags |= BinaryPrimitives.TryReadInt16LittleEndian(buf.AsSpan(2, 1), out o3) ? 4 : 0;
        flags |= BinaryPrimitives.TryReadInt16BigEndian(ReadOnlySpan<byte>.Empty, out o4) ? 8 : 0;
        var sbuf = new byte[2];
        sbuf[0] = 0x6B;
        flags |= BinaryPrimitives.TryWriteInt16LittleEndian(sbuf.AsSpan(0, 1), v) ? 16 : 0;
        flags |= BinaryPrimitives.TryWriteInt16BigEndian(sbuf.AsSpan(0, 1), v) ? 32 : 0;
        if (sbuf[0] != 0x6B) return -1;
        flags |= BinaryPrimitives.TryWriteInt16LittleEndian(sbuf, v) ? 64 : 0;
        int acc = unchecked(flags + rle * 3 + rbe * 5 + rbe2 * 7 + rle2 * 11 + o1 * 13 + o2 * 17 + o3 * 19 + o4 * 23);
        flags = BinaryPrimitives.TryWriteInt16BigEndian(sbuf, v) ? 1 : 0;
        return unchecked(acc + flags + buf[0] + buf[7] + sbuf[0] * 29 + sbuf[1] * 31);
    }

    public static int UInt16Span(int x)
    {
        var buf = new byte[6];
        buf[0] = 0xCC;
        Span<byte> sub = buf.AsSpan(1, 2);
        ushort v = unchecked((ushort)(x * 53 + 0x8001));
        BinaryPrimitives.WriteUInt16BigEndian(sub, v);
        ushort rbe = BinaryPrimitives.ReadUInt16BigEndian(sub);
        ushort rle = BinaryPrimitives.ReadUInt16LittleEndian(sub);
        BinaryPrimitives.WriteUInt16LittleEndian(sub, v);
        ushort rle2 = BinaryPrimitives.ReadUInt16LittleEndian(sub);
        ushort o1 = 11, o2 = 22, o3 = 33, o4 = 44;
        int flags = BinaryPrimitives.TryReadUInt16LittleEndian(sub, out o1) ? 1 : 0;
        flags |= BinaryPrimitives.TryReadUInt16BigEndian(sub, out o2) ? 2 : 0;
        flags |= BinaryPrimitives.TryReadUInt16LittleEndian(buf.AsSpan(1, 1), out o3) ? 4 : 0;
        flags |= BinaryPrimitives.TryReadUInt16BigEndian(buf.AsSpan(1, 1), out o4) ? 8 : 0;
        var sbuf = new byte[2];
        sbuf[0] = 0x7D;
        flags |= BinaryPrimitives.TryWriteUInt16LittleEndian(sbuf.AsSpan(0, 1), v) ? 16 : 0;
        flags |= BinaryPrimitives.TryWriteUInt16BigEndian(sbuf.AsSpan(0, 1), v) ? 32 : 0;
        if (sbuf[0] != 0x7D) return -1;
        flags |= BinaryPrimitives.TryWriteUInt16LittleEndian(sbuf, v) ? 64 : 0;
        flags |= BinaryPrimitives.TryWriteUInt16BigEndian(sbuf, v) ? 128 : 0;
        return unchecked(flags + rbe * 3 + rle * 5 + rle2 * 7 + o1 * 11 + o2 * 13 + o3 * 17 + o4 * 19 + sbuf[0] + sbuf[1] * 23 + buf[0]);
    }

    public static int Int32Span(int x)
    {
        var buf = new byte[10];
        buf[0] = 0x91;
        buf[9] = 0x42;
        Span<byte> sub = buf.AsSpan(3, 4);
        int v = unchecked(x * 1103515245 + 12345);
        BinaryPrimitives.WriteInt32LittleEndian(sub, v);
        int rle = BinaryPrimitives.ReadInt32LittleEndian(sub);
        int rbe = BinaryPrimitives.ReadInt32BigEndian(sub);
        BinaryPrimitives.WriteInt32BigEndian(sub, v);
        int rbe2 = BinaryPrimitives.ReadInt32BigEndian(sub);
        int o1 = 101, o2 = 202, o3 = 303, o4 = 404;
        int flags = BinaryPrimitives.TryReadInt32LittleEndian(sub, out o1) ? 1 : 0;
        flags |= BinaryPrimitives.TryReadInt32BigEndian(sub, out o2) ? 2 : 0;
        flags |= BinaryPrimitives.TryReadInt32LittleEndian(buf.AsSpan(3, 3), out o3) ? 4 : 0;
        flags |= BinaryPrimitives.TryReadInt32BigEndian(buf.AsSpan(3, 3), out o4) ? 8 : 0;
        var sbuf = new byte[4];
        sbuf[0] = 0x5A;
        sbuf[2] = 0xA5;
        flags |= BinaryPrimitives.TryWriteInt32LittleEndian(sbuf.AsSpan(0, 3), v) ? 16 : 0;
        flags |= BinaryPrimitives.TryWriteInt32BigEndian(sbuf.AsSpan(0, 3), v) ? 32 : 0;
        if (sbuf[0] != 0x5A || sbuf[2] != 0xA5) return -1;
        flags |= BinaryPrimitives.TryWriteInt32LittleEndian(sbuf, v) ? 64 : 0;
        flags |= BinaryPrimitives.TryWriteInt32BigEndian(sbuf, v) ? 128 : 0;
        return unchecked(flags ^ rle ^ (rbe * 3) ^ (rbe2 * 5) ^ (o1 * 7) ^ (o2 * 11) ^ (o3 * 13) ^ (o4 * 17) ^ buf[0] ^ buf[9] ^ sbuf[0] ^ (sbuf[3] << 8));
    }

    public static int UInt32Span(int x)
    {
        var buf = new byte[9];
        Span<byte> sub = buf.AsSpan(2, 4);
        uint v = unchecked((uint)x * 2654435761u + 0x80000001u);
        BinaryPrimitives.WriteUInt32BigEndian(sub, v);
        uint rbe = BinaryPrimitives.ReadUInt32BigEndian(sub);
        uint rle = BinaryPrimitives.ReadUInt32LittleEndian(sub);
        BinaryPrimitives.WriteUInt32LittleEndian(sub, v);
        uint rle2 = BinaryPrimitives.ReadUInt32LittleEndian(sub);
        uint o1 = 1u, o2 = 2u, o3 = 3u, o4 = 4u;
        int flags = BinaryPrimitives.TryReadUInt32LittleEndian(sub, out o1) ? 1 : 0;
        flags |= BinaryPrimitives.TryReadUInt32BigEndian(sub, out o2) ? 2 : 0;
        flags |= BinaryPrimitives.TryReadUInt32LittleEndian(buf.AsSpan(2, 3), out o3) ? 4 : 0;
        flags |= BinaryPrimitives.TryReadUInt32BigEndian(buf.AsSpan(2, 3), out o4) ? 8 : 0;
        var sbuf = new byte[4];
        sbuf[1] = 0x3C;
        flags |= BinaryPrimitives.TryWriteUInt32LittleEndian(sbuf.AsSpan(0, 3), v) ? 16 : 0;
        flags |= BinaryPrimitives.TryWriteUInt32BigEndian(sbuf.AsSpan(0, 3), v) ? 32 : 0;
        if (sbuf[1] != 0x3C) return -1;
        flags |= BinaryPrimitives.TryWriteUInt32LittleEndian(sbuf, v) ? 64 : 0;
        flags |= BinaryPrimitives.TryWriteUInt32BigEndian(sbuf, v) ? 128 : 0;
        return unchecked(flags ^ (int)rbe ^ (int)rle ^ (int)rle2 ^ (int)o1 ^ (int)o2 ^ (int)o3 ^ (int)o4 ^ sbuf[0] ^ (sbuf[3] << 8));
    }

    public static int Int64Span(int x)
    {
        var buf = new byte[14];
        Span<byte> sub = buf.AsSpan(3, 8);
        long v = unchecked(((long)x << 31) ^ 0x1122334455667788L);
        BinaryPrimitives.WriteInt64LittleEndian(sub, v);
        long rle = BinaryPrimitives.ReadInt64LittleEndian(sub);
        long rbe = BinaryPrimitives.ReadInt64BigEndian(sub);
        BinaryPrimitives.WriteInt64BigEndian(sub, v);
        long rbe2 = BinaryPrimitives.ReadInt64BigEndian(sub);
        long o1 = 11L, o2 = 22L, o3 = 33L, o4 = 44L;
        int flags = BinaryPrimitives.TryReadInt64LittleEndian(sub, out o1) ? 1 : 0;
        flags |= BinaryPrimitives.TryReadInt64BigEndian(sub, out o2) ? 2 : 0;
        flags |= BinaryPrimitives.TryReadInt64LittleEndian(buf.AsSpan(3, 7), out o3) ? 4 : 0;
        flags |= BinaryPrimitives.TryReadInt64BigEndian(buf.AsSpan(3, 7), out o4) ? 8 : 0;
        var sbuf = new byte[8];
        sbuf[6] = 0xE1;
        flags |= BinaryPrimitives.TryWriteInt64LittleEndian(sbuf.AsSpan(0, 7), v) ? 16 : 0;
        flags |= BinaryPrimitives.TryWriteInt64BigEndian(sbuf.AsSpan(0, 7), v) ? 32 : 0;
        if (sbuf[6] != 0xE1) return -1;
        flags |= BinaryPrimitives.TryWriteInt64LittleEndian(sbuf, v) ? 64 : 0;
        flags |= BinaryPrimitives.TryWriteInt64BigEndian(sbuf, v) ? 128 : 0;
        long sum = unchecked(rle ^ rbe ^ rbe2 ^ o1 ^ o2 ^ o3 ^ o4);
        return unchecked(flags ^ (int)sum ^ (int)(sum >> 32) ^ sbuf[0] ^ (sbuf[7] << 8));
    }

    public static int UInt64Span(int x)
    {
        var buf = new byte[12];
        Span<byte> sub = buf.AsSpan(1, 8);
        ulong v = unchecked((ulong)(uint)x * 0x9E3779B97F4A7C15UL + 0x8000000000000001UL);
        BinaryPrimitives.WriteUInt64BigEndian(sub, v);
        ulong rbe = BinaryPrimitives.ReadUInt64BigEndian(sub);
        ulong rle = BinaryPrimitives.ReadUInt64LittleEndian(sub);
        BinaryPrimitives.WriteUInt64LittleEndian(sub, v);
        ulong rle2 = BinaryPrimitives.ReadUInt64LittleEndian(sub);
        ulong o1 = 1UL, o2 = 2UL, o3 = 3UL, o4 = 4UL;
        int flags = BinaryPrimitives.TryReadUInt64LittleEndian(sub, out o1) ? 1 : 0;
        flags |= BinaryPrimitives.TryReadUInt64BigEndian(sub, out o2) ? 2 : 0;
        flags |= BinaryPrimitives.TryReadUInt64LittleEndian(buf.AsSpan(1, 7), out o3) ? 4 : 0;
        flags |= BinaryPrimitives.TryReadUInt64BigEndian(buf.AsSpan(1, 7), out o4) ? 8 : 0;
        var sbuf = new byte[8];
        sbuf[5] = 0xC3;
        flags |= BinaryPrimitives.TryWriteUInt64LittleEndian(sbuf.AsSpan(0, 7), v) ? 16 : 0;
        flags |= BinaryPrimitives.TryWriteUInt64BigEndian(sbuf.AsSpan(0, 7), v) ? 32 : 0;
        if (sbuf[5] != 0xC3) return -1;
        flags |= BinaryPrimitives.TryWriteUInt64LittleEndian(sbuf, v) ? 64 : 0;
        flags |= BinaryPrimitives.TryWriteUInt64BigEndian(sbuf, v) ? 128 : 0;
        ulong sum = unchecked(rbe ^ rle ^ rle2 ^ o1 ^ o2 ^ o3 ^ o4);
        return unchecked(flags ^ (int)sum ^ (int)(sum >> 32) ^ sbuf[0] ^ (sbuf[7] << 8));
    }

    public static int IntPtrSpan(int x)
    {
        var buf = new byte[12];
        Span<byte> sub = buf.AsSpan(2, 8);
        nint v = (nint)unchecked(((long)x << 21) ^ 0x05060708090A0B0CL);
        BinaryPrimitives.WriteIntPtrLittleEndian(sub, v);
        nint rle = BinaryPrimitives.ReadIntPtrLittleEndian(sub);
        nint rbe = BinaryPrimitives.ReadIntPtrBigEndian(sub);
        BinaryPrimitives.WriteIntPtrBigEndian(sub, v);
        nint rbe2 = BinaryPrimitives.ReadIntPtrBigEndian(sub);
        nint o1 = 1, o2 = 2, o3 = 3, o4 = 4;
        int flags = BinaryPrimitives.TryReadIntPtrLittleEndian(sub, out o1) ? 1 : 0;
        flags |= BinaryPrimitives.TryReadIntPtrBigEndian(sub, out o2) ? 2 : 0;
        flags |= BinaryPrimitives.TryReadIntPtrLittleEndian(buf.AsSpan(2, 7), out o3) ? 4 : 0;
        flags |= BinaryPrimitives.TryReadIntPtrBigEndian(buf.AsSpan(2, 7), out o4) ? 8 : 0;
        var sbuf = new byte[8];
        sbuf[4] = 0x99;
        flags |= BinaryPrimitives.TryWriteIntPtrLittleEndian(sbuf.AsSpan(0, 7), v) ? 16 : 0;
        flags |= BinaryPrimitives.TryWriteIntPtrBigEndian(sbuf.AsSpan(0, 7), v) ? 32 : 0;
        if (sbuf[4] != 0x99) return -1;
        flags |= BinaryPrimitives.TryWriteIntPtrLittleEndian(sbuf, v) ? 64 : 0;
        flags |= BinaryPrimitives.TryWriteIntPtrBigEndian(sbuf, v) ? 128 : 0;
        long sum = unchecked((long)rle ^ (long)rbe ^ (long)rbe2 ^ (long)o1 ^ (long)o2 ^ (long)o3 ^ (long)o4);
        return unchecked(flags ^ (int)sum ^ (int)(sum >> 32) ^ sbuf[0] ^ (sbuf[7] << 8));
    }

    public static int UIntPtrSpan(int x)
    {
        var buf = new byte[12];
        Span<byte> sub = buf.AsSpan(3, 8);
        nuint v = (nuint)unchecked((ulong)(uint)x * 0x102030405060708UL + 0xF0E0D0C0B0A09080UL);
        BinaryPrimitives.WriteUIntPtrBigEndian(sub, v);
        nuint rbe = BinaryPrimitives.ReadUIntPtrBigEndian(sub);
        nuint rle = BinaryPrimitives.ReadUIntPtrLittleEndian(sub);
        BinaryPrimitives.WriteUIntPtrLittleEndian(sub, v);
        nuint rle2 = BinaryPrimitives.ReadUIntPtrLittleEndian(sub);
        nuint o1 = 1, o2 = 2, o3 = 3, o4 = 4;
        int flags = BinaryPrimitives.TryReadUIntPtrLittleEndian(sub, out o1) ? 1 : 0;
        flags |= BinaryPrimitives.TryReadUIntPtrBigEndian(sub, out o2) ? 2 : 0;
        flags |= BinaryPrimitives.TryReadUIntPtrLittleEndian(buf.AsSpan(3, 7), out o3) ? 4 : 0;
        flags |= BinaryPrimitives.TryReadUIntPtrBigEndian(buf.AsSpan(3, 7), out o4) ? 8 : 0;
        var sbuf = new byte[8];
        sbuf[3] = 0x77;
        flags |= BinaryPrimitives.TryWriteUIntPtrLittleEndian(sbuf.AsSpan(0, 7), v) ? 16 : 0;
        flags |= BinaryPrimitives.TryWriteUIntPtrBigEndian(sbuf.AsSpan(0, 7), v) ? 32 : 0;
        if (sbuf[3] != 0x77) return -1;
        flags |= BinaryPrimitives.TryWriteUIntPtrLittleEndian(sbuf, v) ? 64 : 0;
        flags |= BinaryPrimitives.TryWriteUIntPtrBigEndian(sbuf, v) ? 128 : 0;
        ulong sum = unchecked((ulong)rbe ^ (ulong)rle ^ (ulong)rle2 ^ (ulong)o1 ^ (ulong)o2 ^ (ulong)o3 ^ (ulong)o4);
        return unchecked(flags ^ (int)sum ^ (int)(sum >> 32) ^ sbuf[0] ^ (sbuf[7] << 8));
    }

    public static int SingleSpan(int x)
    {
        var buf = new byte[8];
        Span<byte> sub = buf.AsSpan(2, 4);
        int raw = x == 0 ? unchecked((int)0x80000000u)
                : x == 1 ? 0x7FC12345
                : x == -1 ? 0x00000001
                : unchecked((x & 0x7F7FFFFF) | 0x3F800000);
        float v = BitConverter.Int32BitsToSingle(raw);
        BinaryPrimitives.WriteSingleBigEndian(sub, v);
        int beBits = BitConverter.SingleToInt32Bits(BinaryPrimitives.ReadSingleBigEndian(sub));
        BinaryPrimitives.WriteSingleLittleEndian(sub, v);
        int leBits = BitConverter.SingleToInt32Bits(BinaryPrimitives.ReadSingleLittleEndian(sub));
        float o1 = 1.5f, o2 = 2.5f, o3 = 3.5f, o4 = 4.5f;
        int flags = BinaryPrimitives.TryReadSingleLittleEndian(sub, out o1) ? 1 : 0;
        flags |= BinaryPrimitives.TryReadSingleBigEndian(sub, out o2) ? 2 : 0;
        flags |= BinaryPrimitives.TryReadSingleLittleEndian(buf.AsSpan(2, 3), out o3) ? 4 : 0;
        flags |= BinaryPrimitives.TryReadSingleBigEndian(buf.AsSpan(2, 3), out o4) ? 8 : 0;
        var sbuf = new byte[4];
        sbuf[2] = 0x5E;
        flags |= BinaryPrimitives.TryWriteSingleLittleEndian(sbuf.AsSpan(0, 3), v) ? 16 : 0;
        flags |= BinaryPrimitives.TryWriteSingleBigEndian(sbuf.AsSpan(0, 3), v) ? 32 : 0;
        if (sbuf[2] != 0x5E) return -1;
        flags |= BinaryPrimitives.TryWriteSingleLittleEndian(sbuf, v) ? 64 : 0;
        flags |= BinaryPrimitives.TryWriteSingleBigEndian(sbuf, v) ? 128 : 0;
        return unchecked(flags ^ beBits ^ leBits
            ^ BitConverter.SingleToInt32Bits(o1)
            ^ BitConverter.SingleToInt32Bits(o2)
            ^ BitConverter.SingleToInt32Bits(o3)
            ^ BitConverter.SingleToInt32Bits(o4)
            ^ sbuf[0] ^ (sbuf[3] << 8));
    }

    public static int DoubleSpan(int x)
    {
        var buf = new byte[12];
        Span<byte> sub = buf.AsSpan(2, 8);
        long raw = x == 0 ? unchecked((long)0x8000000000000000UL)
                 : x == 1 ? 0x7FF8123456789ABCL
                 : x == -1 ? 1L
                 : unchecked((((long)x << 20) & 0x000FFFFFFFFFFFFFL) | 0x3FF0000000000000L);
        double v = BitConverter.Int64BitsToDouble(raw);
        BinaryPrimitives.WriteDoubleBigEndian(sub, v);
        long beBits = BitConverter.DoubleToInt64Bits(BinaryPrimitives.ReadDoubleBigEndian(sub));
        BinaryPrimitives.WriteDoubleLittleEndian(sub, v);
        long leBits = BitConverter.DoubleToInt64Bits(BinaryPrimitives.ReadDoubleLittleEndian(sub));
        double o1 = 1.25, o2 = 2.25, o3 = 3.25, o4 = 4.25;
        int flags = BinaryPrimitives.TryReadDoubleLittleEndian(sub, out o1) ? 1 : 0;
        flags |= BinaryPrimitives.TryReadDoubleBigEndian(sub, out o2) ? 2 : 0;
        flags |= BinaryPrimitives.TryReadDoubleLittleEndian(buf.AsSpan(2, 7), out o3) ? 4 : 0;
        flags |= BinaryPrimitives.TryReadDoubleBigEndian(buf.AsSpan(2, 7), out o4) ? 8 : 0;
        var sbuf = new byte[8];
        sbuf[4] = 0x6F;
        flags |= BinaryPrimitives.TryWriteDoubleLittleEndian(sbuf.AsSpan(0, 7), v) ? 16 : 0;
        flags |= BinaryPrimitives.TryWriteDoubleBigEndian(sbuf.AsSpan(0, 7), v) ? 32 : 0;
        if (sbuf[4] != 0x6F) return -1;
        flags |= BinaryPrimitives.TryWriteDoubleLittleEndian(sbuf, v) ? 64 : 0;
        flags |= BinaryPrimitives.TryWriteDoubleBigEndian(sbuf, v) ? 128 : 0;
        long sum = unchecked(beBits ^ leBits
            ^ BitConverter.DoubleToInt64Bits(o1)
            ^ BitConverter.DoubleToInt64Bits(o2)
            ^ BitConverter.DoubleToInt64Bits(o3)
            ^ BitConverter.DoubleToInt64Bits(o4));
        return unchecked(flags ^ (int)sum ^ (int)(sum >> 32) ^ sbuf[0] ^ (sbuf[7] << 8));
    }

    public static int HalfSpan(int x)
    {
        var buf = new byte[6];
        Span<byte> sub = buf.AsSpan(2, 2);
        short raw = x == 0 ? unchecked((short)0x8000) : unchecked((short)(x * 257 + 0x3C00));
        Half v = BitConverter.Int16BitsToHalf(raw);
        BinaryPrimitives.WriteHalfBigEndian(sub, v);
        short beBits = BitConverter.HalfToInt16Bits(BinaryPrimitives.ReadHalfBigEndian(sub));
        BinaryPrimitives.WriteHalfLittleEndian(sub, v);
        short leBits = BitConverter.HalfToInt16Bits(BinaryPrimitives.ReadHalfLittleEndian(sub));
        Half o1 = v, o2 = v, o3 = v, o4 = v;
        int flags = BinaryPrimitives.TryReadHalfLittleEndian(sub, out o1) ? 1 : 0;
        flags |= BinaryPrimitives.TryReadHalfBigEndian(sub, out o2) ? 2 : 0;
        flags |= BinaryPrimitives.TryReadHalfLittleEndian(buf.AsSpan(2, 1), out o3) ? 4 : 0;
        flags |= BinaryPrimitives.TryReadHalfBigEndian(buf.AsSpan(2, 1), out o4) ? 8 : 0;
        var sbuf = new byte[2];
        sbuf[0] = 0x4D;
        flags |= BinaryPrimitives.TryWriteHalfLittleEndian(sbuf.AsSpan(0, 1), v) ? 16 : 0;
        flags |= BinaryPrimitives.TryWriteHalfBigEndian(sbuf.AsSpan(0, 1), v) ? 32 : 0;
        if (sbuf[0] != 0x4D) return -1;
        flags |= BinaryPrimitives.TryWriteHalfLittleEndian(sbuf, v) ? 64 : 0;
        flags |= BinaryPrimitives.TryWriteHalfBigEndian(sbuf, v) ? 128 : 0;
        return unchecked(flags + beBits * 3 + leBits * 5
            + BitConverter.HalfToInt16Bits(o1) * 7 + BitConverter.HalfToInt16Bits(o2) * 11
            + BitConverter.HalfToInt16Bits(o3) * 13 + BitConverter.HalfToInt16Bits(o4) * 17
            + sbuf[0] * 19 + sbuf[1] * 23);
    }

    public static int Int128Span(int x)
    {
        var buf = new byte[20];
        Span<byte> sub = buf.AsSpan(2, 16);
        Int128 v = new Int128(unchecked((ulong)(long)x ^ 0x0102030405060708UL), unchecked((ulong)(uint)x * 0x102030405UL + 9UL));
        BinaryPrimitives.WriteInt128BigEndian(sub, v);
        Int128 rbe = BinaryPrimitives.ReadInt128BigEndian(sub);
        BinaryPrimitives.WriteInt128LittleEndian(sub, rbe);
        Int128 rle = BinaryPrimitives.ReadInt128LittleEndian(sub);
        Int128 o1 = v, o2 = v, o3 = v, o4 = v;
        int flags = BinaryPrimitives.TryReadInt128LittleEndian(sub, out o1) ? 1 : 0;
        flags |= BinaryPrimitives.TryReadInt128BigEndian(sub, out o2) ? 2 : 0;
        flags |= BinaryPrimitives.TryReadInt128LittleEndian(buf.AsSpan(2, 15), out o3) ? 4 : 0;
        flags |= BinaryPrimitives.TryReadInt128BigEndian(buf.AsSpan(2, 15), out o4) ? 8 : 0;
        var sbuf = new byte[16];
        sbuf[14] = 0x8B;
        flags |= BinaryPrimitives.TryWriteInt128LittleEndian(sbuf.AsSpan(0, 15), v) ? 16 : 0;
        flags |= BinaryPrimitives.TryWriteInt128BigEndian(sbuf.AsSpan(0, 15), v) ? 32 : 0;
        if (sbuf[14] != 0x8B) return -1;
        flags |= BinaryPrimitives.TryWriteInt128LittleEndian(sbuf, rle) ? 64 : 0;
        flags |= BinaryPrimitives.TryWriteInt128BigEndian(sbuf, o1) ? 128 : 0;
        var chk = new byte[48];
        BinaryPrimitives.WriteInt128LittleEndian(chk.AsSpan(0, 16), o2);
        BinaryPrimitives.WriteInt128LittleEndian(chk.AsSpan(16, 16), o3);
        BinaryPrimitives.WriteInt128LittleEndian(chk.AsSpan(32, 16), o4);
        int acc = flags;
        for (int i = 0; i < sbuf.Length; ++i) acc = unchecked(acc * 31 + sbuf[i]);
        for (int i = 0; i < chk.Length; ++i) acc = unchecked(acc * 37 + chk[i]);
        return acc;
    }

    public static int UInt128Span(int x)
    {
        var buf = new byte[20];
        Span<byte> sub = buf.AsSpan(3, 16);
        UInt128 v = new UInt128(unchecked((ulong)(uint)(x + 5) * 0xF1E2D3C4B5A69788UL), unchecked((ulong)(long)x ^ 0x8877665544332211UL));
        BinaryPrimitives.WriteUInt128BigEndian(sub, v);
        UInt128 rbe = BinaryPrimitives.ReadUInt128BigEndian(sub);
        BinaryPrimitives.WriteUInt128LittleEndian(sub, rbe);
        UInt128 rle = BinaryPrimitives.ReadUInt128LittleEndian(sub);
        UInt128 o1 = v, o2 = v, o3 = v, o4 = v;
        int flags = BinaryPrimitives.TryReadUInt128LittleEndian(sub, out o1) ? 1 : 0;
        flags |= BinaryPrimitives.TryReadUInt128BigEndian(sub, out o2) ? 2 : 0;
        flags |= BinaryPrimitives.TryReadUInt128LittleEndian(buf.AsSpan(3, 15), out o3) ? 4 : 0;
        flags |= BinaryPrimitives.TryReadUInt128BigEndian(buf.AsSpan(3, 15), out o4) ? 8 : 0;
        var sbuf = new byte[16];
        sbuf[13] = 0x7E;
        flags |= BinaryPrimitives.TryWriteUInt128LittleEndian(sbuf.AsSpan(0, 15), v) ? 16 : 0;
        flags |= BinaryPrimitives.TryWriteUInt128BigEndian(sbuf.AsSpan(0, 15), v) ? 32 : 0;
        if (sbuf[13] != 0x7E) return -1;
        flags |= BinaryPrimitives.TryWriteUInt128LittleEndian(sbuf, rle) ? 64 : 0;
        flags |= BinaryPrimitives.TryWriteUInt128BigEndian(sbuf, o1) ? 128 : 0;
        var chk = new byte[48];
        BinaryPrimitives.WriteUInt128LittleEndian(chk.AsSpan(0, 16), o2);
        BinaryPrimitives.WriteUInt128LittleEndian(chk.AsSpan(16, 16), o3);
        BinaryPrimitives.WriteUInt128LittleEndian(chk.AsSpan(32, 16), o4);
        int acc = flags;
        for (int i = 0; i < sbuf.Length; ++i) acc = unchecked(acc * 31 + sbuf[i]);
        for (int i = 0; i < chk.Length; ++i) acc = unchecked(acc * 37 + chk[i]);
        return acc;
    }

    public static int StackAllocSlices(int x)
    {
        Span<byte> buf = stackalloc byte[20];
        buf.Fill(0xA5);
        BinaryPrimitives.WriteInt16BigEndian(buf.Slice(1, 2), unchecked((short)(x + 7)));
        BinaryPrimitives.WriteInt32LittleEndian(buf.Slice(3, 4), x ^ 0x55AA55AA);
        BinaryPrimitives.WriteInt64BigEndian(buf.Slice(7, 8), unchecked(((long)x << 16) ^ 0x0102030405060708L));
        BinaryPrimitives.WriteSingleBigEndian(buf.Slice(15, 4), x * 0.5f + 3.25f);
        ReadOnlySpan<byte> ro = buf;
        short s = BinaryPrimitives.ReadInt16BigEndian(ro.Slice(1, 2));
        int i = BinaryPrimitives.ReadInt32LittleEndian(ro.Slice(3, 4));
        long l = BinaryPrimitives.ReadInt64BigEndian(ro.Slice(7, 8));
        float f = BinaryPrimitives.ReadSingleBigEndian(ro.Slice(15, 4));
        int badOut = 999;
        if (BinaryPrimitives.TryReadInt32BigEndian(ro.Slice(17, 3), out badOut)) return -1;
        if (badOut != 0) return -2;
        if (BinaryPrimitives.TryWriteInt64LittleEndian(buf.Slice(13, 7), l)) return -3;
        if (buf[0] != 0xA5 || buf[19] != 0xA5) return -4;
        return unchecked(s + i + (int)l + (int)(l >> 32) + BitConverter.SingleToInt32Bits(f));
    }

    public static int ShortSpanParamNameAndRecovery(int x)
    {
        int acc = x;
        var b7 = new byte[7];
        b7[0] = 0x33;
        b7[6] = 0x77;
        try { BinaryPrimitives.ReadInt16LittleEndian(b7.AsSpan(0, 1)); return -1; }
        catch (ArgumentOutOfRangeException ex) { acc ^= ex.ParamName == "length" ? 0x101 : 0x7001; }
        try { BinaryPrimitives.ReadInt32BigEndian(b7.AsSpan(0, 3)); return -2; }
        catch (ArgumentOutOfRangeException ex) { acc ^= ex.ParamName == "length" ? 0x202 : 0x7002; }
        try { BinaryPrimitives.ReadInt64BigEndian(b7); return -3; }
        catch (ArgumentOutOfRangeException ex) { acc ^= ex.ParamName == "length" ? 0x404 : 0x7003; }
        try { BinaryPrimitives.ReadDoubleLittleEndian(ReadOnlySpan<byte>.Empty); return -4; }
        catch (ArgumentOutOfRangeException ex) { acc ^= ex.ParamName == "length" ? 0x808 : 0x7004; }
        try { BinaryPrimitives.WriteInt32LittleEndian(b7.AsSpan(0, 3), x); return -5; }
        catch (ArgumentOutOfRangeException ex) { acc ^= ex.ParamName == "length" ? 0x1010 : 0x7005; }
        try { BinaryPrimitives.WriteInt64BigEndian(b7, (long)x); return -6; }
        catch (ArgumentOutOfRangeException ex) { acc ^= ex.ParamName == "length" ? 0x2020 : 0x7006; }
        if (b7[0] != 0x33 || b7[6] != 0x77) return -7;
        // Same-method recovery after unwinds
        var full = new byte[8];
        BinaryPrimitives.WriteInt64BigEndian(full, unchecked(((long)x << 24) ^ 0x123456789ABCDEF0L));
        long recovered = BinaryPrimitives.ReadInt64BigEndian(full);
        return unchecked(acc ^ (int)recovered ^ (int)(recovered >> 32));
    }

    public static int GcRootsAndSubslices(int x)
    {
        var a = new byte[16];
        var b = new byte[16];
        Span<byte> sa = a.AsSpan(3, 8);
        Span<byte> sb = b.AsSpan(5, 8);
        long v = unchecked(((long)x * 0x102030405L) ^ 0x76543210FEDCBA98L);
        BinaryPrimitives.WriteInt64BigEndian(sa, v);
        GC.Collect();
        long r1 = BinaryPrimitives.ReadInt64BigEndian(sa);
        if (!BinaryPrimitives.TryWriteInt64LittleEndian(sb, r1)) return -1;
        GC.Collect();
        if (!BinaryPrimitives.TryReadInt64LittleEndian(sb, out long r2)) return -2;
        GC.Collect();
        if (r1 != v || r2 != v) return -3;
        return unchecked((int)r2 ^ (int)(r2 >> 32) ^ a[3] ^ (b[5] << 8));
    }

    public static int Main()
    {
        int[] inputs = { 0, 1, -1, int.MinValue, int.MaxValue };
        string[] names =
        {
            nameof(ReverseSmall), nameof(ReverseInt3264), nameof(ReverseNativeWide),
            nameof(Int16Span), nameof(UInt16Span), nameof(Int32Span), nameof(UInt32Span),
            nameof(Int64Span), nameof(UInt64Span), nameof(IntPtrSpan), nameof(UIntPtrSpan),
            nameof(SingleSpan), nameof(DoubleSpan), nameof(HalfSpan),
            nameof(Int128Span), nameof(UInt128Span),
            nameof(StackAllocSlices), nameof(ShortSpanParamNameAndRecovery), nameof(GcRootsAndSubslices),
        };
        foreach (string name in names)
        {
            MethodInfo m = typeof(BinaryPrimitivesCases).GetMethod(name, BindingFlags.Public | BindingFlags.Static)!;
            Console.Write("BinaryPrimitivesCases\t" + name);
            foreach (int x in inputs)
                Console.Write("\t" + (int)m.Invoke(null, new object[] { x })!);
            Console.WriteLine();
        }
        return 0;
    }
}
