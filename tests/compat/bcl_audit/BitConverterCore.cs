using System;
using C = System.BitConverter;

public static class Entry
{
    private static int HashString(string s)
    {
        if (s is null) return -1;
        int h = 17;
        for (int i = 0; i < s.Length; i++) h = unchecked(h * 31 + s[i]);
        return h;
    }

    private static int HashBytes(ReadOnlySpan<byte> data)
    {
        int h = 23;
        for (int i = 0; i < data.Length; i++) h = unchecked(h * 31 + data[i]);
        return h;
    }

    public static int BoolCharInt16(int x)
    {
        int h = 1;
        bool b0 = (x & 1) != 0;
        byte[] bBytes = C.GetBytes(b0);
        if (bBytes.Length != 1) return -1;
        h = unchecked(h * 31 + bBytes[0]);

        byte[] rawBool = [(byte)0, (byte)1, (byte)0x42, (byte)(x & 0xFF)];
        if (C.ToBoolean(rawBool, 0) || !C.ToBoolean(rawBool, 1) || !C.ToBoolean(rawBool, 2)) return -2;
        ReadOnlySpan<byte> roBool = rawBool;
        if (C.ToBoolean(roBool) || !C.ToBoolean(roBool.Slice(2, 1))) return -3;

        Span<byte> stackBuf = stackalloc byte[6];
        stackBuf.Fill(0xAA);
        if (C.TryWriteBytes(stackBuf.Slice(0, 0), true) || stackBuf[0] != 0xAA) return -4;
        if (!C.TryWriteBytes(stackBuf.Slice(1, 1), C.ToBoolean(rawBool, 3))) return -5;
        if (stackBuf[0] != 0xAA || stackBuf[2] != 0xAA) return -6;
        h = unchecked(h * 31 + HashBytes(stackBuf));

        char ch = (x & 2) != 0 ? '\uD83D' : (char)(unchecked((ushort)(x * 257 + 0x1234)));
        byte[] chBytes = C.GetBytes(ch);
        if (chBytes.Length != 2 || C.ToChar(chBytes, 0) != ch || C.ToChar(chBytes) != ch) return -7;
        stackBuf.Fill(0x55);
        if (C.TryWriteBytes(stackBuf.Slice(1, 1), ch) || stackBuf[1] != 0x55) return -8;
        if (!C.TryWriteBytes(stackBuf.Slice(2, 2), ch) || C.ToChar(stackBuf.Slice(2, 2)) != ch) return -9;
        if (stackBuf[1] != 0x55 || stackBuf[4] != 0x55) return -10;
        h = unchecked(h * 31 + HashBytes(chBytes));

        short i16 = x == 0 ? short.MinValue : x == -1 ? (short)-1 : unchecked((short)(x ^ 0x805A));
        byte[] i16Bytes = C.GetBytes(i16);
        if (i16Bytes.Length != 2 || C.ToInt16(i16Bytes, 0) != i16 || C.ToInt16(i16Bytes) != i16) return -11;
        byte[] heapBuf = new byte[6];
        heapBuf.AsSpan().Fill(0xCC);
        if (C.TryWriteBytes(heapBuf.AsSpan(3, 1), i16) || heapBuf[3] != 0xCC) return -12;
        if (!C.TryWriteBytes(heapBuf.AsSpan(2, 2), i16) || C.ToInt16(heapBuf, 2) != i16) return -13;
        if (heapBuf[1] != 0xCC || heapBuf[4] != 0xCC) return -14;
        h = unchecked(h * 31 + HashBytes(heapBuf));

        ushort u16 = x == 0 ? (ushort)0x8000 : unchecked((ushort)(x ^ 0xF0A5));
        byte[] u16Bytes = C.GetBytes(u16);
        if (u16Bytes.Length != 2 || C.ToUInt16(u16Bytes, 0) != u16 || C.ToUInt16(u16Bytes) != u16) return -15;
        stackBuf.Fill(0x77);
        if (C.TryWriteBytes(stackBuf.Slice(0, 1), u16) || stackBuf[0] != 0x77) return -16;
        if (!C.TryWriteBytes(stackBuf.Slice(1, 3), u16) || C.ToUInt16(stackBuf.Slice(1, 2)) != u16) return -17;
        if (stackBuf[0] != 0x77 || stackBuf[3] != 0x77) return -18;
        h = unchecked(h * 31 + HashBytes(stackBuf));
        return h;
    }

    public static int Int32AndInt64(int x)
    {
        int h = 3;
        int i32 = x ^ 0x12345678;
        byte[] i32Bytes = C.GetBytes(i32);
        if (i32Bytes.Length != 4 || C.ToInt32(i32Bytes, 0) != i32 || C.ToInt32(i32Bytes) != i32) return -1;
        Span<byte> sb = stackalloc byte[12];
        sb.Fill(0x99);
        if (C.TryWriteBytes(sb.Slice(1, 3), i32) || sb[1] != 0x99) return -2;
        if (!C.TryWriteBytes(sb.Slice(2, 4), i32) || C.ToInt32(sb.Slice(2, 4)) != i32) return -3;
        if (sb[1] != 0x99 || sb[6] != 0x99) return -4;
        h = unchecked(h * 31 + HashBytes(sb));

        uint u32 = unchecked((uint)x ^ 0x89ABCDEFu);
        byte[] u32Bytes = C.GetBytes(u32);
        if (u32Bytes.Length != 4 || C.ToUInt32(u32Bytes, 0) != u32 || C.ToUInt32(u32Bytes) != u32) return -5;
        byte[] hb = new byte[12];
        hb.AsSpan().Fill(0x66);
        if (C.TryWriteBytes(hb.AsSpan(5, 3), u32) || hb[5] != 0x66) return -6;
        if (!C.TryWriteBytes(hb.AsSpan(4, 4), u32) || C.ToUInt32(hb, 4) != u32) return -7;
        if (hb[3] != 0x66 || hb[8] != 0x66) return -8;
        h = unchecked(h * 31 + HashBytes(hb));

        long i64 = (long)x * 0x01020304050607L ^ unchecked((long)0x8070605040302010UL);
        byte[] i64Bytes = C.GetBytes(i64);
        if (i64Bytes.Length != 8 || C.ToInt64(i64Bytes, 0) != i64 || C.ToInt64(i64Bytes) != i64) return -9;
        sb.Fill(0x33);
        if (C.TryWriteBytes(sb.Slice(1, 7), i64) || sb[1] != 0x33) return -10;
        if (!C.TryWriteBytes(sb.Slice(2, 8), i64) || C.ToInt64(sb.Slice(2, 8)) != i64) return -11;
        if (sb[1] != 0x33 || sb[10] != 0x33) return -12;
        h = unchecked(h * 31 + HashBytes(sb));

        ulong u64 = unchecked((ulong)i64 ^ 0xFEDCBA9876543210UL);
        byte[] u64Bytes = C.GetBytes(u64);
        if (u64Bytes.Length != 8 || C.ToUInt64(u64Bytes, 0) != u64 || C.ToUInt64(u64Bytes) != u64) return -13;
        hb.AsSpan().Fill(0x44);
        if (C.TryWriteBytes(hb.AsSpan(2, 7), u64) || hb[2] != 0x44) return -14;
        if (!C.TryWriteBytes(hb.AsSpan(1, 8), u64) || C.ToUInt64(hb, 1) != u64) return -15;
        if (hb[0] != 0x44 || hb[9] != 0x44) return -16;
        h = unchecked(h * 31 + HashBytes(hb));
        return h;
    }

    public static int Wide128(int x)
    {
        int h = 5;
        byte[] src = new byte[20];
        for (int i = 0; i < src.Length; i++) src[i] = unchecked((byte)(x * 13 + i * 29 + 7));
        src[17] |= 0x80; // ensure high bit set for signed/unsigned distinction

        Int128 s1 = C.ToInt128(src, 2);
        Int128 s2 = C.ToInt128(src.AsSpan(2, 16));
        byte[] sb1 = C.GetBytes(s1);
        byte[] sb2 = C.GetBytes(s2);
        if (sb1.Length != 16 || sb2.Length != 16) return -1;
        for (int i = 0; i < 16; i++)
            if (sb1[i] != src[2 + i] || sb2[i] != src[2 + i]) return -2;

        Span<byte> stackOut = stackalloc byte[20];
        stackOut.Fill(0xE1);
        if (C.TryWriteBytes(stackOut.Slice(1, 15), s1) || stackOut[1] != 0xE1) return -3;
        if (!C.TryWriteBytes(stackOut.Slice(2, 16), s1)) return -4;
        if (stackOut[1] != 0xE1 || stackOut[18] != 0xE1) return -5;
        byte[] sb3 = C.GetBytes(C.ToInt128(stackOut.Slice(2, 16)));
        for (int i = 0; i < 16; i++) if (sb3[i] != src[2 + i]) return -6;
        h = unchecked(h * 31 + HashBytes(stackOut));

        UInt128 u1 = C.ToUInt128(src, 3);
        UInt128 u2 = C.ToUInt128(src.AsSpan(3, 16));
        byte[] ub1 = C.GetBytes(u1);
        byte[] ub2 = C.GetBytes(u2);
        if (ub1.Length != 16 || ub2.Length != 16) return -7;
        for (int i = 0; i < 16; i++)
            if (ub1[i] != src[3 + i] || ub2[i] != src[3 + i]) return -8;

        byte[] heapOut = new byte[20];
        heapOut.AsSpan().Fill(0xD2);
        if (C.TryWriteBytes(heapOut.AsSpan(2, 15), u1) || heapOut[2] != 0xD2) return -9;
        if (!C.TryWriteBytes(heapOut.AsSpan(1, 16), u1)) return -10;
        if (heapOut[0] != 0xD2 || heapOut[17] != 0xD2) return -11;
        byte[] ub3 = C.GetBytes(C.ToUInt128(heapOut, 1));
        for (int i = 0; i < 16; i++) if (ub3[i] != src[3 + i]) return -12;
        h = unchecked(h * 31 + HashBytes(heapOut));
        return h;
    }

    public static int FloatAndHalfBits(int x)
    {
        int h = 7;
        // Half patterns: +0, -0, +Inf, -Inf, subnormal, qNaN, sNaN (0x7C01, 0xFC55)
        ushort[] halfPatterns = [0x0000, 0x8000, 0x7C00, 0xFC00, 0x0001, 0x03FF, 0x7E5A, 0x7C01, 0xFC55];
        ushort hp = halfPatterns[(x & 0x7FFFFFFF) % halfPatterns.Length];
        byte[] hIn = [(byte)0xEE, (byte)(hp & 0xFF), (byte)(hp >> 8), (byte)0xEE];
        Half hvArr = C.ToHalf(hIn, 1);
        Half hvSpan = C.ToHalf(hIn.AsSpan(1, 2));
        byte[] hOut1 = C.GetBytes(hvArr);
        if (hOut1.Length != 2 || hOut1[0] != hIn[1] || hOut1[1] != hIn[2]) return -1;
        Span<byte> s2 = stackalloc byte[4];
        s2.Fill(0xA5);
        if (C.TryWriteBytes(s2.Slice(1, 1), hvSpan) || s2[1] != 0xA5) return -2;
        if (!C.TryWriteBytes(s2.Slice(1, 2), hvSpan) || s2[1] != hIn[1] || s2[2] != hIn[2]) return -3;
        if (s2[0] != 0xA5 || s2[3] != 0xA5) return -4;
        h = unchecked(h * 31 + HashBytes(s2));

        // Single patterns: +0, -0, +Inf, -Inf, subnormal, qNaN, sNaN (0x7F800001, 0xFF812345)
        uint[] f32Patterns = [0x00000000u, 0x80000000u, 0x7F800000u, 0xFF800000u,
                              0x00000001u, 0x007FFFFFu, 0x7FC12345u, 0x7F800001u, 0xFF812345u];
        uint fp = f32Patterns[(x & 0x7FFFFFFF) % f32Patterns.Length];
        byte[] fIn = [(byte)0x11, (byte)fp, (byte)(fp >> 8), (byte)(fp >> 16), (byte)(fp >> 24), (byte)0x22];
        float fvArr = C.ToSingle(fIn, 1);
        float fvSpan = C.ToSingle(fIn.AsSpan(1, 4));
        byte[] fOut1 = C.GetBytes(fvArr);
        if (fOut1.Length != 4) return -5;
        for (int i = 0; i < 4; i++) if (fOut1[i] != fIn[1 + i]) return -6;
        Span<byte> s4 = stackalloc byte[6];
        s4.Fill(0xB4);
        if (C.TryWriteBytes(s4.Slice(1, 3), fvSpan) || s4[1] != 0xB4) return -7;
        if (!C.TryWriteBytes(s4.Slice(1, 4), fvSpan) || s4[0] != 0xB4 || s4[5] != 0xB4) return -8;
        for (int i = 0; i < 4; i++) if (s4[1 + i] != fIn[1 + i]) return -9;
        h = unchecked(h * 31 + HashBytes(s4));

        // Double patterns: +0, -0, +Inf, -Inf, subnormal, qNaN, sNaN (0x7FF0000000000001, 0xFFF0000000005678)
        ulong[] f64Patterns = [0x0000000000000000UL, 0x8000000000000000UL, 0x7FF0000000000000UL,
                               0xFFF0000000000000UL, 0x0000000000000001UL, 0x000FFFFFFFFFFFFFUL,
                               0x7FF8000000001234UL, 0x7FF0000000000001UL, 0xFFF0000000005678UL];
        ulong dp = f64Patterns[(x & 0x7FFFFFFF) % f64Patterns.Length];
        byte[] dIn = new byte[10];
        dIn[0] = 0x33;
        for (int i = 0; i < 8; i++) dIn[1 + i] = (byte)(dp >> (8 * i));
        dIn[9] = 0x44;
        double dvArr = C.ToDouble(dIn, 1);
        double dvSpan = C.ToDouble(dIn.AsSpan(1, 8));
        byte[] dOut1 = C.GetBytes(dvArr);
        if (dOut1.Length != 8) return -10;
        for (int i = 0; i < 8; i++) if (dOut1[i] != dIn[1 + i]) return -11;
        byte[] dOut2 = new byte[10];
        dOut2.AsSpan().Fill(0xC3);
        if (C.TryWriteBytes(dOut2.AsSpan(1, 7), dvSpan) || dOut2[1] != 0xC3) return -12;
        if (!C.TryWriteBytes(dOut2.AsSpan(1, 8), dvSpan) || dOut2[0] != 0xC3 || dOut2[9] != 0xC3) return -13;
        for (int i = 0; i < 8; i++) if (dOut2[1 + i] != dIn[1 + i]) return -14;
        h = unchecked(h * 31 + HashBytes(dOut2));
        return h;
    }

    public static int HexToString(int x)
    {
        byte[] empty = [];
        if (C.ToString(empty) != "" || C.ToString(empty, 0) != "" || C.ToString(empty, 0, 0) != "") return -1;

        byte[] single = [(byte)0x0A];
        if (C.ToString(single) != "0A" || C.ToString(single, 0) != "0A" || C.ToString(single, 0, 1) != "0A") return -2;

        byte[] data = [0x00, 0x09, 0x0A, 0x1F, 0x7B, 0x89, 0xAB, 0xCD, 0xEF, (byte)x];
        if (C.ToString(data, 0, 0) != "" || C.ToString(data, 5, 0) != "") return -3;
        string sAll = C.ToString(data);
        string sTail = C.ToString(data, 4);
        string sMid = C.ToString(data, 2, 4);
        GC.Collect();
        if (sMid != "0A-1F-7B-89") return -4;
        if (sTail != sAll.Substring(12)) return -5;
        return unchecked(HashString(sAll) * 31 + HashString(sTail) * 7 + HashString(sMid));
    }

    public static int ArrayErrorsAndDetails(int x)
    {
        int h = 11;
        try { C.ToBoolean(null!, 0); return -1; }
        catch (ArgumentNullException ex)
        {
            if (ex.ParamName != "value") return -2;
            h = unchecked(h * 31 + HashString(ex.Message));
        }
        try { C.ToInt16(null!, 0); return -3; }
        catch (ArgumentNullException ex)
        {
            if (ex.ParamName != "value") return -4;
            h = unchecked(h * 31 + HashString(ex.Message));
        }
        try { C.ToInt32(null!, 0); return -5; }
        catch (ArgumentNullException ex)
        {
            if (ex.ParamName != "value") return -6;
            h = unchecked(h * 31 + HashString(ex.Message));
        }
        try { C.ToInt64(null!, 0); return -7; }
        catch (ArgumentNullException ex)
        {
            if (ex.ParamName != "value") return -8;
            h = unchecked(h * 31 + HashString(ex.Message));
        }
        try { C.ToInt128(null!, 0); return -9; }
        catch (ArgumentNullException ex)
        {
            if (ex.ParamName != "value") return -10;
            h = unchecked(h * 31 + HashString(ex.Message));
        }
        try { C.ToUInt128(null!, 0); return -11; }
        catch (ArgumentNullException ex)
        {
            if (ex.ParamName != "value") return -12;
            h = unchecked(h * 31 + HashString(ex.Message));
        }

        byte[] empty = [];
        try { C.ToInt32(empty, 0); return -13; }
        catch (ArgumentOutOfRangeException ex)
        {
            if (ex.ParamName != "startIndex") return -14;
            h = unchecked(h * 31 + HashString(ex.Message));
        }
        byte[] four = [1, 2, 3, 4];
        try { C.ToBoolean(four, x < 0 ? -1 : 4); return -15; }
        catch (ArgumentOutOfRangeException ex)
        {
            if (ex.ParamName != "startIndex") return -16;
            h = unchecked(h * 31 + HashString(ex.Message));
        }
        try { C.ToInt32(four, 1); return -17; }
        catch (ArgumentException ex)
        {
            if (ex.ParamName != "value") return -18;
            h = unchecked(h * 31 + HashString(ex.Message));
        }
        try { C.ToInt64(four, 0); return -19; }
        catch (ArgumentException ex)
        {
            if (ex.ParamName != "value") return -20;
            h = unchecked(h * 31 + HashString(ex.Message));
        }
        try { C.ToInt128(four, 0); return -21; }
        catch (ArgumentException ex)
        {
            if (ex.ParamName != "value") return -22;
            h = unchecked(h * 31 + HashString(ex.Message));
        }
        try { C.ToHalf(new byte[1], 0); return -23; }
        catch (ArgumentException ex)
        {
            if (ex.ParamName != "value") return -24;
            h = unchecked(h * 31 + HashString(ex.Message));
        }
        GC.Collect();
        // Verify recovery after exceptions
        return unchecked(h * 31 + C.ToInt32(four, 0) + (x & 7));
    }

    public static int SpanAndHexErrors(int x)
    {
        int h = 13;
        ReadOnlySpan<byte> empty = ReadOnlySpan<byte>.Empty;
        Span<byte> s15 = stackalloc byte[15];
        try { C.ToBoolean(empty); return -1; }
        catch (ArgumentOutOfRangeException ex)
        {
            if (ex.ParamName != "value") return -2;
            h = unchecked(h * 31 + HashString(ex.Message));
        }
        try { C.ToChar(s15.Slice(0, 1)); return -3; }
        catch (ArgumentOutOfRangeException ex)
        {
            if (ex.ParamName != "value") return -4;
            h = unchecked(h * 31 + HashString(ex.Message));
        }
        try { C.ToInt32(s15.Slice(0, 3)); return -5; }
        catch (ArgumentOutOfRangeException ex)
        {
            if (ex.ParamName != "value") return -6;
            h = unchecked(h * 31 + HashString(ex.Message));
        }
        try { C.ToInt64(s15.Slice(0, 7)); return -7; }
        catch (ArgumentOutOfRangeException ex)
        {
            if (ex.ParamName != "value") return -8;
            h = unchecked(h * 31 + HashString(ex.Message));
        }
        try { C.ToInt128(s15); return -9; }
        catch (ArgumentOutOfRangeException ex)
        {
            if (ex.ParamName != "value") return -10;
            h = unchecked(h * 31 + HashString(ex.Message));
        }
        try { C.ToUInt128(s15); return -11; }
        catch (ArgumentOutOfRangeException ex)
        {
            if (ex.ParamName != "value") return -12;
            h = unchecked(h * 31 + HashString(ex.Message));
        }
        try { C.ToHalf(s15.Slice(0, 1)); return -13; }
        catch (ArgumentOutOfRangeException ex)
        {
            if (ex.ParamName != "value") return -14;
            h = unchecked(h * 31 + HashString(ex.Message));
        }
        try { C.ToSingle(s15.Slice(0, 3)); return -15; }
        catch (ArgumentOutOfRangeException ex)
        {
            if (ex.ParamName != "value") return -16;
            h = unchecked(h * 31 + HashString(ex.Message));
        }
        try { C.ToDouble(s15.Slice(0, 7)); return -17; }
        catch (ArgumentOutOfRangeException ex)
        {
            if (ex.ParamName != "value") return -18;
            h = unchecked(h * 31 + HashString(ex.Message));
        }

        // Hex ToString errors (all 3 overloads + ThrowIfNegative ActualValue/Message)
        try { C.ToString(null!); return -19; }
        catch (ArgumentNullException ex)
        {
            if (ex.ParamName != "value") return -20;
            h = unchecked(h * 31 + HashString(ex.Message));
        }
        try { C.ToString(null!, 0); return -21; }
        catch (ArgumentNullException ex)
        {
            if (ex.ParamName != "value") return -22;
            h = unchecked(h * 31 + HashString(ex.Message));
        }
        try { C.ToString(null!, 0, 0); return -23; }
        catch (ArgumentNullException ex)
        {
            if (ex.ParamName != "value") return -24;
            h = unchecked(h * 31 + HashString(ex.Message));
        }

        byte[] three = [0x10, 0x20, 0x30];
        try { C.ToString(three, x < 0 ? -1 : 3); return -25; }
        catch (ArgumentOutOfRangeException ex)
        {
            if (ex.ParamName != "startIndex") return -26;
            h = unchecked(h * 31 + HashString(ex.Message));
        }
        try { C.ToString(three, 0, -1); return -27; }
        catch (ArgumentOutOfRangeException ex)
        {
            if (ex.ParamName != "length") return -28;
            if (ex.ActualValue is not int av || av != -1) return -29;
            h = unchecked(h * 31 + HashString(ex.Message));
        }
        try { C.ToString(three, 1, 3); return -30; }
        catch (ArgumentException ex)
        {
            if (ex.ParamName != "value") return -31;
            h = unchecked(h * 31 + HashString(ex.Message));
        }
        // Recovery after all errors
        return unchecked(h * 31 + HashString(C.ToString(three, 1, 2)));
    }

    public static int PreservedScalarInterop(int x)
    {
        int h = C.IsLittleEndian ? 1 : 2;
        short hs = unchecked((short)(x ^ 0x7E31));
        Half h1 = C.Int16BitsToHalf(hs);
        Half h2 = C.UInt16BitsToHalf(unchecked((ushort)(x ^ 0x8000)));
        if (C.HalfToInt16Bits(C.ToHalf(C.GetBytes(h1), 0)) != C.HalfToInt16Bits(h1)) return -1;
        if (C.HalfToUInt16Bits(C.ToHalf(C.GetBytes(h2))) != C.HalfToUInt16Bits(h2)) return -2;

        float f1 = C.Int32BitsToSingle(x ^ 0x7FC12345);
        float f2 = C.UInt32BitsToSingle(unchecked((uint)x ^ 0x80000000u));
        if (C.SingleToInt32Bits(C.ToSingle(C.GetBytes(f1), 0)) != C.SingleToInt32Bits(f1)) return -3;
        if (C.SingleToUInt32Bits(C.ToSingle(C.GetBytes(f2))) != C.SingleToUInt32Bits(f2)) return -4;

        double d1 = C.Int64BitsToDouble(0x7FF8000000000123L ^ x);
        double d2 = C.UInt64BitsToDouble(0x8000000000000000UL ^ unchecked((uint)x));
        if (C.DoubleToInt64Bits(C.ToDouble(C.GetBytes(d1), 0)) != C.DoubleToInt64Bits(d1)) return -5;
        if (C.DoubleToUInt64Bits(C.ToDouble(C.GetBytes(d2))) != C.DoubleToUInt64Bits(d2)) return -6;

        h = unchecked(h * 31 + C.HalfToInt16Bits(h1) + C.HalfToUInt16Bits(h2));
        h = unchecked(h * 31 + C.SingleToInt32Bits(f1) + (int)C.SingleToUInt32Bits(f2));
        long dl = C.DoubleToInt64Bits(d1);
        ulong du = C.DoubleToUInt64Bits(d2);
        h = unchecked(h * 31 + (int)dl + (int)(dl >> 32) + (int)du + (int)(du >> 32));
        return h;
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [
            BoolCharInt16,
            Int32AndInt64,
            Wide128,
            FloatAndHalfBits,
            HexToString,
            ArrayErrorsAndDetails,
            SpanAndHexErrors,
            PreservedScalarInterop,
        ];
        foreach (var run in methods)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
