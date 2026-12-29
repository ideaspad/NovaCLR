using System;
using B = System.Buffers.Binary.BinaryPrimitives;

public static class BinaryCases
{
    public static int ReverseSmall(int x) =>
        B.ReverseEndianness((byte)x) + B.ReverseEndianness((sbyte)(x + 37)) * 3
        + B.ReverseEndianness((short)(x - 123)) * 7 + B.ReverseEndianness((ushort)x) * 11;

    public static int ReverseWide(int x)
    {
        long a = B.ReverseEndianness((long)x * 1234567 + 0xA5);
        ulong b = B.ReverseEndianness((ulong)(uint)x * 0x112233445UL);
        return B.ReverseEndianness(x) ^ (int)B.ReverseEndianness((uint)(x + 77))
            ^ (int)(a + (a >> 32) + (long)b + (long)(b >> 32));
    }

    public static int ReverseNative(int x)
    {
        nint a = B.ReverseEndianness((nint)x);
        nuint b = B.ReverseEndianness((nuint)(uint)(x + 43));
        int shift = IntPtr.Size == 8 ? 32 : 16;
        return (int)a + (int)(a >> shift) * 7 + (int)b * 9 + (int)(b >> shift) * 11;
    }

    public static int Slice(int x)
    {
        var data = new byte[10];
        data[0] = (byte)(x + 13);
        data[9] = 123;
        Span<byte> span = data;
        var inner = span.Slice(1).Slice(0, 8);
        B.WriteInt32BigEndian(inner.Slice(1), x + 37);
        ReadOnlySpan<byte> view = inner;
        var suffix = view.Slice(1, 4);
        int value = B.ReadInt32LittleEndian(suffix);
        return value + data[0] + data[9] + data.Length + suffix.Length + inner.Length +
            (view.Slice(8).IsEmpty && !span.IsEmpty ? 77 : 1);
    }

    public static int SliceFailure(int x)
    {
        Span<byte> data = new byte[6];
        try { return data.Slice(x < 0 ? -1 : 4, 3).Length; }
        catch (ArgumentOutOfRangeException) { return x ^ 37; }
    }

    public static int TryRead(int x)
    {
        var bytes = new byte[x < 0 ? 3 : 4];
        bytes[0] = 0x81;
        bytes[1] = (byte)x;
        bytes[2] = 0xFF;
        int a = 17, b = 31;
        uint c = 43, d = 59;
        int result = B.TryReadInt32BigEndian(bytes, out a) ? 1 : 2;
        result += B.TryReadInt32LittleEndian(bytes, out b) ? 4 : 8;
        result += B.TryReadUInt32BigEndian(bytes, out c) ? 16 : 32;
        result += B.TryReadUInt32LittleEndian(bytes, out d) ? 64 : 128;
        return result + a * 5 + b * 7 + (int)c * 11 + (int)d * 13;
    }

    public static int ShortRead(int x)
    {
        byte[] data = x < 0 ? null! : new byte[7];
        try { return (int)B.ReadInt64BigEndian(data); }
        catch (ArgumentOutOfRangeException) { return x ^ 83; }
    }

    public static int ShortWrite(int x)
    {
        var data = new byte[4];
        data[0] = 37;
        try { B.WriteUInt64LittleEndian(data, (ulong)x); }
        catch (ArgumentOutOfRangeException) { return data[0] + x; }
        return 0;
    }

    public static int Int16RoundTrip(int x)
    {
        var bytes = new byte[2];
        short value = (short)(x - 456);
        B.WriteInt16BigEndian(bytes, value);
        int result = (int)B.ReadInt16BigEndian(bytes) + bytes[0] + bytes[1] * 7;
        B.WriteInt16LittleEndian(bytes, value);
        result += (int)B.ReadInt16LittleEndian(bytes) + bytes[0] * 11 + bytes[1] * 13;
        var attempt = new byte[x < 0 ? 1 : 2];
        attempt[0] = 113;
        result += B.TryWriteInt16BigEndian(attempt, value) ? 1 : 2;
        result += attempt[0] * 17;
        result += B.TryWriteInt16LittleEndian(attempt, value) ? 4 : 8;
        return result + attempt[0] * 19;
    }

    public static int UInt16RoundTrip(int x)
    {
        var bytes = new byte[2];
        ushort value = (ushort)(x + 37);
        B.WriteUInt16BigEndian(bytes, value);
        int result = (int)B.ReadUInt16BigEndian(bytes) + bytes[0] + bytes[1] * 7;
        B.WriteUInt16LittleEndian(bytes, value);
        result += (int)B.ReadUInt16LittleEndian(bytes) + bytes[0] * 11 + bytes[1] * 13;
        var attempt = new byte[x < 0 ? 1 : 2];
        attempt[0] = 113;
        result += B.TryWriteUInt16BigEndian(attempt, value) ? 1 : 2;
        result += attempt[0] * 17;
        result += B.TryWriteUInt16LittleEndian(attempt, value) ? 4 : 8;
        return result + attempt[0] * 19;
    }

    public static int Int32RoundTrip(int x)
    {
        var bytes = new byte[4];
        int value = x - 1357;
        B.WriteInt32BigEndian(bytes, value);
        int result = (int)B.ReadInt32BigEndian(bytes) + bytes[0] + bytes[3] * 7;
        B.WriteInt32LittleEndian(bytes, value);
        result += (int)B.ReadInt32LittleEndian(bytes) + bytes[0] * 11 + bytes[3] * 13;
        var attempt = new byte[x < 0 ? 1 : 4];
        attempt[0] = 113;
        result += B.TryWriteInt32BigEndian(attempt, value) ? 1 : 2;
        result += attempt[0] * 17;
        result += B.TryWriteInt32LittleEndian(attempt, value) ? 4 : 8;
        return result + attempt[0] * 19;
    }

    public static int UInt32RoundTrip(int x)
    {
        var bytes = new byte[4];
        uint value = (uint)x + 0xA0B0C0D0u;
        B.WriteUInt32BigEndian(bytes, value);
        int result = (int)B.ReadUInt32BigEndian(bytes) + bytes[0] + bytes[3] * 7;
        B.WriteUInt32LittleEndian(bytes, value);
        result += (int)B.ReadUInt32LittleEndian(bytes) + bytes[0] * 11 + bytes[3] * 13;
        var attempt = new byte[x < 0 ? 1 : 4];
        attempt[0] = 113;
        result += B.TryWriteUInt32BigEndian(attempt, value) ? 1 : 2;
        result += attempt[0] * 17;
        result += B.TryWriteUInt32LittleEndian(attempt, value) ? 4 : 8;
        return result + attempt[0] * 19;
    }

    public static int Int64RoundTrip(int x)
    {
        var bytes = new byte[8];
        long value = (long)x * 0x102030405L + 43;
        B.WriteInt64BigEndian(bytes, value);
        int result = (int)B.ReadInt64BigEndian(bytes) + bytes[0] + bytes[7] * 7;
        B.WriteInt64LittleEndian(bytes, value);
        result += (int)B.ReadInt64LittleEndian(bytes) + bytes[0] * 11 + bytes[7] * 13;
        var attempt = new byte[x < 0 ? 1 : 8];
        attempt[0] = 113;
        result += B.TryWriteInt64BigEndian(attempt, value) ? 1 : 2;
        result += attempt[0] * 17;
        result += B.TryWriteInt64LittleEndian(attempt, value) ? 4 : 8;
        return result + attempt[0] * 19;
    }

    public static int UInt64RoundTrip(int x)
    {
        var bytes = new byte[8];
        ulong value = (ulong)(uint)x * 0xA1B2C3D4UL + 17;
        B.WriteUInt64BigEndian(bytes, value);
        int result = (int)B.ReadUInt64BigEndian(bytes) + bytes[0] + bytes[7] * 7;
        B.WriteUInt64LittleEndian(bytes, value);
        result += (int)B.ReadUInt64LittleEndian(bytes) + bytes[0] * 11 + bytes[7] * 13;
        var attempt = new byte[x < 0 ? 1 : 8];
        attempt[0] = 113;
        result += B.TryWriteUInt64BigEndian(attempt, value) ? 1 : 2;
        result += attempt[0] * 17;
        result += B.TryWriteUInt64LittleEndian(attempt, value) ? 4 : 8;
        return result + attempt[0] * 19;
    }

    public static int IntPtrRoundTrip(int x)
    {
        var bytes = new byte[8];
        nint value = (nint)(x - 197);
        B.WriteIntPtrBigEndian(bytes, value);
        int result = (int)B.ReadIntPtrBigEndian(bytes) + bytes[0] + bytes[7] * 7;
        B.WriteIntPtrLittleEndian(bytes, value);
        result += (int)B.ReadIntPtrLittleEndian(bytes) + bytes[0] * 11 + bytes[7] * 13;
        var attempt = new byte[x < 0 ? 1 : 8];
        attempt[0] = 113;
        result += B.TryWriteIntPtrBigEndian(attempt, value) ? 1 : 2;
        result += attempt[0] * 17;
        result += B.TryWriteIntPtrLittleEndian(attempt, value) ? 4 : 8;
        return result + attempt[0] * 19;
    }

    public static int UIntPtrRoundTrip(int x)
    {
        var bytes = new byte[8];
        nuint value = (nuint)(uint)(x + 223);
        B.WriteUIntPtrBigEndian(bytes, value);
        int result = (int)B.ReadUIntPtrBigEndian(bytes) + bytes[0] + bytes[7] * 7;
        B.WriteUIntPtrLittleEndian(bytes, value);
        result += (int)B.ReadUIntPtrLittleEndian(bytes) + bytes[0] * 11 + bytes[7] * 13;
        var attempt = new byte[x < 0 ? 1 : 8];
        attempt[0] = 113;
        result += B.TryWriteUIntPtrBigEndian(attempt, value) ? 1 : 2;
        result += attempt[0] * 17;
        result += B.TryWriteUIntPtrLittleEndian(attempt, value) ? 4 : 8;
        return result + attempt[0] * 19;
    }

    public static int SingleRoundTrip(int x)
    {
        var bytes = new byte[4];
        float value = x * 0.25f + 21.5f;
        B.WriteSingleBigEndian(bytes, value);
        int result = (int)(B.ReadSingleBigEndian(bytes) * 0.5f) + bytes[0] + bytes[3] * 7;
        B.WriteSingleLittleEndian(bytes, value);
        result += (int)(B.ReadSingleLittleEndian(bytes) * 0.5f) + bytes[0] * 11 + bytes[3] * 13;
        var attempt = new byte[x < 0 ? 1 : 4];
        attempt[0] = 113;
        result += B.TryWriteSingleBigEndian(attempt, value) ? 1 : 2;
        result += attempt[0] * 17;
        result += B.TryWriteSingleLittleEndian(attempt, value) ? 4 : 8;
        return result + attempt[0] * 19;
    }

    public static int DoubleRoundTrip(int x)
    {
        var bytes = new byte[8];
        double value = x * 0.75 + 10.875;
        B.WriteDoubleBigEndian(bytes, value);
        int result = (int)(B.ReadDoubleBigEndian(bytes) * 0.5) + bytes[0] + bytes[7] * 7;
        B.WriteDoubleLittleEndian(bytes, value);
        result += (int)(B.ReadDoubleLittleEndian(bytes) * 0.5) + bytes[0] * 11 + bytes[7] * 13;
        var attempt = new byte[x < 0 ? 1 : 8];
        attempt[0] = 113;
        result += B.TryWriteDoubleBigEndian(attempt, value) ? 1 : 2;
        result += attempt[0] * 17;
        result += B.TryWriteDoubleLittleEndian(attempt, value) ? 4 : 8;
        return result + attempt[0] * 19;
    }
}
