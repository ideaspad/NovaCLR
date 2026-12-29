using System;
using System.Buffers.Binary;

public static class Numeric23Cases
{
    public static int BitsSByte(int x)
    {
        sbyte a = (sbyte)x;
        int h = (int)sbyte.LeadingZeroCount(a) * 67 + (int)sbyte.TrailingZeroCount(a);
        h = h * 67 + (int)sbyte.PopCount(a);
        h = h * 67 + (int)sbyte.Log2((sbyte)(sbyte.MaxValue & a));
        h = h * 7 + (sbyte.IsPow2(a) ? 1 : 0) + (sbyte.IsEvenInteger(a) ? 2 : 0) + (sbyte.IsOddInteger(a) ? 4 : 0);
        sbyte l = sbyte.RotateLeft(a, x - 3);
        sbyte r = sbyte.RotateRight(a, x + 1);
        return (h * 31 + (int)l) * 31 + (int)r;
    }

    public static int CompareSByte(int x)
    {
        sbyte a = (sbyte)x;
        sbyte b = (sbyte)(~x);
        var pair = sbyte.DivRem(a, (sbyte)7);
        int h = (int)pair.Quotient * 31 + (int)pair.Remainder;
        h = (h * 31 + (int)sbyte.Max(a, b)) * 31 + (int)sbyte.Min(a, b);
        h = (h * 31 + sbyte.Sign(a)) * 31 + (int)sbyte.Clamp(a, -3, 17);
        h = h * 7 + (sbyte.IsPositive(a) ? 2 : 0) + (sbyte.IsNegative(a) ? 1 : 0);
        h = (h * 31 + (int)sbyte.MaxMagnitude(a, b)) * 31 + (int)sbyte.MinMagnitude(a, b);
        sbyte m = (sbyte)(sbyte.MaxValue & a);
        h = (h * 31 + (int)sbyte.CopySign(m, b)) * 31 + (int)sbyte.Abs((sbyte)(-m));
        return h;
    }

    public static int BitsByte(int x)
    {
        byte a = (byte)x;
        int h = (int)byte.LeadingZeroCount(a) * 67 + (int)byte.TrailingZeroCount(a);
        h = h * 67 + (int)byte.PopCount(a);
        h = h * 67 + (int)byte.Log2(a);
        h = h * 7 + (byte.IsPow2(a) ? 1 : 0) + (byte.IsEvenInteger(a) ? 2 : 0) + (byte.IsOddInteger(a) ? 4 : 0);
        byte l = byte.RotateLeft(a, x - 3);
        byte r = byte.RotateRight(a, x + 1);
        return (h * 31 + (int)l) * 31 + (int)r;
    }

    public static int CompareByte(int x)
    {
        byte a = (byte)x;
        byte b = (byte)(~x);
        var pair = byte.DivRem(a, (byte)7);
        int h = (int)pair.Quotient * 31 + (int)pair.Remainder;
        h = (h * 31 + (int)byte.Max(a, b)) * 31 + (int)byte.Min(a, b);
        h = (h * 31 + byte.Sign(a)) * 31 + (int)byte.Clamp(a, 3, 17);
        return h;
    }

    public static int BitsInt16(int x)
    {
        short a = (short)x;
        int h = (int)short.LeadingZeroCount(a) * 67 + (int)short.TrailingZeroCount(a);
        h = h * 67 + (int)short.PopCount(a);
        h = h * 67 + (int)short.Log2((short)(short.MaxValue & a));
        h = h * 7 + (short.IsPow2(a) ? 1 : 0) + (short.IsEvenInteger(a) ? 2 : 0) + (short.IsOddInteger(a) ? 4 : 0);
        short l = short.RotateLeft(a, x - 3);
        short r = short.RotateRight(a, x + 1);
        return (h * 31 + (int)l) * 31 + (int)r;
    }

    public static int CompareInt16(int x)
    {
        short a = (short)x;
        short b = (short)(~x);
        var pair = short.DivRem(a, (short)7);
        int h = (int)pair.Quotient * 31 + (int)pair.Remainder;
        h = (h * 31 + (int)short.Max(a, b)) * 31 + (int)short.Min(a, b);
        h = (h * 31 + short.Sign(a)) * 31 + (int)short.Clamp(a, -3, 17);
        h = h * 7 + (short.IsPositive(a) ? 2 : 0) + (short.IsNegative(a) ? 1 : 0);
        h = (h * 31 + (int)short.MaxMagnitude(a, b)) * 31 + (int)short.MinMagnitude(a, b);
        short m = (short)(short.MaxValue & a);
        h = (h * 31 + (int)short.CopySign(m, b)) * 31 + (int)short.Abs((short)(-m));
        return h;
    }

    public static int BitsUInt16(int x)
    {
        ushort a = (ushort)x;
        int h = (int)ushort.LeadingZeroCount(a) * 67 + (int)ushort.TrailingZeroCount(a);
        h = h * 67 + (int)ushort.PopCount(a);
        h = h * 67 + (int)ushort.Log2(a);
        h = h * 7 + (ushort.IsPow2(a) ? 1 : 0) + (ushort.IsEvenInteger(a) ? 2 : 0) + (ushort.IsOddInteger(a) ? 4 : 0);
        ushort l = ushort.RotateLeft(a, x - 3);
        ushort r = ushort.RotateRight(a, x + 1);
        return (h * 31 + (int)l) * 31 + (int)r;
    }

    public static int CompareUInt16(int x)
    {
        ushort a = (ushort)x;
        ushort b = (ushort)(~x);
        var pair = ushort.DivRem(a, (ushort)7);
        int h = (int)pair.Quotient * 31 + (int)pair.Remainder;
        h = (h * 31 + (int)ushort.Max(a, b)) * 31 + (int)ushort.Min(a, b);
        h = (h * 31 + ushort.Sign(a)) * 31 + (int)ushort.Clamp(a, 3, 17);
        return h;
    }

    public static int BitsInt32(int x)
    {
        int a = (int)x;
        int h = (int)int.LeadingZeroCount(a) * 67 + (int)int.TrailingZeroCount(a);
        h = h * 67 + (int)int.PopCount(a);
        h = h * 67 + (int)int.Log2((int)(int.MaxValue & a));
        h = h * 7 + (int.IsPow2(a) ? 1 : 0) + (int.IsEvenInteger(a) ? 2 : 0) + (int.IsOddInteger(a) ? 4 : 0);
        int l = int.RotateLeft(a, x - 3);
        int r = int.RotateRight(a, x + 1);
        return (h * 31 + (int)l) * 31 + (int)r;
    }

    public static int CompareInt32(int x)
    {
        int a = (int)x;
        int b = (int)(~x);
        var pair = int.DivRem(a, (int)7);
        int h = (int)pair.Quotient * 31 + (int)pair.Remainder;
        h = (h * 31 + (int)int.Max(a, b)) * 31 + (int)int.Min(a, b);
        h = (h * 31 + int.Sign(a)) * 31 + (int)int.Clamp(a, -3, 17);
        h = h * 7 + (int.IsPositive(a) ? 2 : 0) + (int.IsNegative(a) ? 1 : 0);
        h = (h * 31 + (int)int.MaxMagnitude(a, b)) * 31 + (int)int.MinMagnitude(a, b);
        int m = (int)(int.MaxValue & a);
        h = (h * 31 + (int)int.CopySign(m, b)) * 31 + (int)int.Abs((int)(-m));
        return h;
    }

    public static int BitsUInt32(int x)
    {
        uint a = (uint)x;
        int h = (int)uint.LeadingZeroCount(a) * 67 + (int)uint.TrailingZeroCount(a);
        h = h * 67 + (int)uint.PopCount(a);
        h = h * 67 + (int)uint.Log2(a);
        h = h * 7 + (uint.IsPow2(a) ? 1 : 0) + (uint.IsEvenInteger(a) ? 2 : 0) + (uint.IsOddInteger(a) ? 4 : 0);
        uint l = uint.RotateLeft(a, x - 3);
        uint r = uint.RotateRight(a, x + 1);
        return (h * 31 + (int)l) * 31 + (int)r;
    }

    public static int CompareUInt32(int x)
    {
        uint a = (uint)x;
        uint b = (uint)(~x);
        var pair = uint.DivRem(a, (uint)7);
        int h = (int)pair.Quotient * 31 + (int)pair.Remainder;
        h = (h * 31 + (int)uint.Max(a, b)) * 31 + (int)uint.Min(a, b);
        h = (h * 31 + uint.Sign(a)) * 31 + (int)uint.Clamp(a, 3, 17);
        return h;
    }

    public static int BitsInt64(int x)
    {
        long a = (((long)x << 32) | (uint)(x ^ 37));
        int h = (int)long.LeadingZeroCount(a) * 67 + (int)long.TrailingZeroCount(a);
        h = h * 67 + (int)long.PopCount(a);
        h = h * 67 + (int)long.Log2((long)(long.MaxValue & a));
        h = h * 7 + (long.IsPow2(a) ? 1 : 0) + (long.IsEvenInteger(a) ? 2 : 0) + (long.IsOddInteger(a) ? 4 : 0);
        long l = long.RotateLeft(a, x - 3);
        long r = long.RotateRight(a, x + 1);
        return (h * 31 + (int)l) * 31 + (int)r + (int)(l >> 32) * 7 + (int)(r >> 32);
    }

    public static int CompareInt64(int x)
    {
        long a = (((long)x << 32) | (uint)(x ^ 37));
        long b = (long)(~x);
        var pair = long.DivRem(a, (long)7);
        int h = (int)pair.Quotient * 31 + (int)pair.Remainder;
        h = (h * 31 + (int)long.Max(a, b)) * 31 + (int)long.Min(a, b);
        h = (h * 31 + long.Sign(a)) * 31 + (int)long.Clamp(a, -3, 17);
        h = h * 7 + (long.IsPositive(a) ? 2 : 0) + (long.IsNegative(a) ? 1 : 0);
        h = (h * 31 + (int)long.MaxMagnitude(a, b)) * 31 + (int)long.MinMagnitude(a, b);
        long m = (long)(long.MaxValue & a);
        h = (h * 31 + (int)long.CopySign(m, b)) * 31 + (int)long.Abs((long)(-m));
        return h;
    }

    public static int BitsUInt64(int x)
    {
        ulong a = (((ulong)x << 32) | (uint)(x ^ 37));
        int h = (int)ulong.LeadingZeroCount(a) * 67 + (int)ulong.TrailingZeroCount(a);
        h = h * 67 + (int)ulong.PopCount(a);
        h = h * 67 + (int)ulong.Log2(a);
        h = h * 7 + (ulong.IsPow2(a) ? 1 : 0) + (ulong.IsEvenInteger(a) ? 2 : 0) + (ulong.IsOddInteger(a) ? 4 : 0);
        ulong l = ulong.RotateLeft(a, x - 3);
        ulong r = ulong.RotateRight(a, x + 1);
        return (h * 31 + (int)l) * 31 + (int)r + (int)(l >> 32) * 7 + (int)(r >> 32);
    }

    public static int CompareUInt64(int x)
    {
        ulong a = (((ulong)x << 32) | (uint)(x ^ 37));
        ulong b = (ulong)(~x);
        var pair = ulong.DivRem(a, (ulong)7);
        int h = (int)pair.Quotient * 31 + (int)pair.Remainder;
        h = (h * 31 + (int)ulong.Max(a, b)) * 31 + (int)ulong.Min(a, b);
        h = (h * 31 + ulong.Sign(a)) * 31 + (int)ulong.Clamp(a, 3, 17);
        return h;
    }

    public static int Extremes(int x)
    {
        int h = 0;
        sbyte negative = (sbyte)((x & 1) - 2);
        try { h += sbyte.CopySign(sbyte.MinValue, (sbyte)x); }
        catch (OverflowException) { h += 17; }
        try { h += (int)long.CopySign(long.MinValue, x); }
        catch (OverflowException) { h += 19; }
        try { h += short.Abs((short)((x & 1) + short.MinValue)); }
        catch (OverflowException) { h += 23; }
        try { h += sbyte.Log2(negative); }
        catch (ArgumentOutOfRangeException) { h += 29; }
        try { h += (int)long.Log2(negative); }
        catch (ArgumentOutOfRangeException) { h += 31; }
        h = h * 37 + sbyte.MinMagnitude(-7, 7) + short.MaxMagnitude(-7, 7) * 11;
        h = h * 37 + int.MaxMagnitude(int.MinValue, x);
        return h * 37 + (int)(long.MinMagnitude((long)x, long.MinValue) >> 32);
    }

    public static int Products(int x)
    {
        long a = int.BigMul(x, ~x);
        ulong b = uint.BigMul((uint)x, (uint)~x);
        Span<byte> data = new byte[16];
        BinaryPrimitives.WriteInt128LittleEndian(data, long.BigMul(a, (long)x << 31));
        int h = BinaryPrimitives.ReadInt32LittleEndian(data.Slice(8));
        BinaryPrimitives.WriteUInt128LittleEndian(data, ulong.BigMul(b, (ulong)x << 31));
        return h * 37 + BinaryPrimitives.ReadInt32LittleEndian(data.Slice(8)) + (int)(a ^ (long)b);
    }

    public static int SingleCircular(int x)
    {
        float a = ((x & 15) - 6) * 0.0625f;
        var pair = float.SinCosPi(a);
        int h = (int)(pair.Item1 * 997) * 31 + (int)(pair.Item2 * 997);
        h = (h * 31 + (int)(float.SinPi(a) * 991)) * 31 + (int)(float.CosPi(a) * 991);
        h = h * 31 + (int)(float.TanPi(a * 0.425f) * 991);
        h = h * 31 + (int)(float.AcosPi(a) * 991);
        h = h * 31 + (int)(float.AsinPi(a) * 991);
        h = h * 31 + (int)(float.AtanPi(a) * 991);
        return h * 31 + (int)(float.Atan2Pi(a, -1) * 991);
    }

    public static int SingleRoots(int x)
    {
        float a = ((x & 7) + 1) * 0.125f;
        int h = (int)(float.ExpM1(a) * 997);
        h = (h * 31 + (int)(float.Exp2(a) * 997)) * 31 + (int)(float.Exp2M1(a) * 997);
        h = (h * 31 + (int)(float.Exp10(a) * 997)) * 31 + (int)(float.Exp10M1(a) * 997);
        h = (h * 31 + (int)(float.LogP1(a) * 997)) * 31 + (int)(float.Log2P1(a) * 997);
        h = h * 31 + (int)(float.Log10P1(a) * 997);
        h = h * 31 + (int)(float.RootN(-a, -3) * 997);
        h = h * 31 + (float.IsNaN(float.RootN(-a, 4)) ? 3 : 0);
        return h * 31 + (float.IsNaN(float.RootN(a, 0)) ? 7 : 0);
    }

    public static int SingleInterpolation(int x)
    {
        float a = ((x & 7) - 3) * 0.25f;
        int h = (int)(float.DegreesToRadians(a) * 10007);
        h = h * 31 + (int)(float.RadiansToDegrees(a) * 997);
        h = h * 31 + (int)(float.Lerp(-2, 8, a) * 32);
        h = h * 31 + (int)(float.ClampNative(a, -0.25f, 0.375f) * 32);
        h = h * 31 + (int)(float.MinNative(a, -0.125f) * 32);
        return h * 31 + (int)(float.MaxNative(a, 0.125f) * 32);
    }

    public static int DoubleCircular(int x)
    {
        double a = ((x & 15) - 6) * 0.0625;
        var pair = double.SinCosPi(a);
        int h = (int)(pair.Item1 * 997) * 31 + (int)(pair.Item2 * 997);
        h = (h * 31 + (int)(double.SinPi(a) * 991)) * 31 + (int)(double.CosPi(a) * 991);
        h = h * 31 + (int)(double.TanPi(a * 0.425) * 991);
        h = h * 31 + (int)(double.AcosPi(a) * 991);
        h = h * 31 + (int)(double.AsinPi(a) * 991);
        h = h * 31 + (int)(double.AtanPi(a) * 991);
        return h * 31 + (int)(double.Atan2Pi(a, -1) * 991);
    }

    public static int DoubleRoots(int x)
    {
        double a = ((x & 7) + 1) * 0.125;
        int h = (int)(double.ExpM1(a) * 997);
        h = (h * 31 + (int)(double.Exp2(a) * 997)) * 31 + (int)(double.Exp2M1(a) * 997);
        h = (h * 31 + (int)(double.Exp10(a) * 997)) * 31 + (int)(double.Exp10M1(a) * 997);
        h = (h * 31 + (int)(double.LogP1(a) * 997)) * 31 + (int)(double.Log2P1(a) * 997);
        h = h * 31 + (int)(double.Log10P1(a) * 997);
        h = h * 31 + (int)(double.RootN(-a, -3) * 997);
        h = h * 31 + (double.IsNaN(double.RootN(-a, 4)) ? 3 : 0);
        return h * 31 + (double.IsNaN(double.RootN(a, 0)) ? 7 : 0);
    }

    public static int DoubleInterpolation(int x)
    {
        double a = ((x & 7) - 3) * 0.25;
        int h = (int)(double.DegreesToRadians(a) * 10007);
        h = h * 31 + (int)(double.RadiansToDegrees(a) * 997);
        h = h * 31 + (int)(double.Lerp(-2, 8, a) * 32);
        h = h * 31 + (int)(double.ClampNative(a, -0.25, 0.375) * 32);
        h = h * 31 + (int)(double.MinNative(a, -0.125) * 32);
        return h * 31 + (int)(double.MaxNative(a, 0.125) * 32);
    }

    public static int SignedZeros(int x)
    {
        double a = x < 0 ? -1.0 : 1.0;
        int h = double.IsNegative(double.SinPi(a)) ? 1 : 0;
        if (double.IsNegative(double.TanPi(a))) h |= 2;
        if (double.IsNegative(double.TanPi(a * 1.5))) h |= 4;
        if (float.IsPositiveInfinity(float.TanPi((float)a * 0.5f))) h |= 8;
        if (float.IsNegative(float.CosPi((float)a * 0.5f))) h |= 16;
        if (double.IsNegativeInfinity(double.RootN(-0.0, -3))) h |= 32;
        if (double.IsNaN(double.CosPi(double.PositiveInfinity))) h |= 64;
        return h;
    }
}
