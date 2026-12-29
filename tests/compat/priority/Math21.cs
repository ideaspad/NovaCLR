using System;
using System.Buffers.Binary;
using System.Numerics;

public static class Math21Cases
{
    public static int DivSbyte(int x)
    {
        var result = Math.DivRem((sbyte)x, (sbyte)(x < 0 ? -7 : 3));
        return (int)result.Quotient * 31 + (int)result.Remainder;
    }

    public static int DivByte(int x)
    {
        var result = Math.DivRem((byte)x, (byte)7);
        return (int)result.Quotient * 31 + (int)result.Remainder;
    }

    public static int DivShort(int x)
    {
        var result = Math.DivRem((short)x, (short)(x < 0 ? -7 : 3));
        return (int)result.Quotient * 31 + (int)result.Remainder;
    }

    public static int DivUshort(int x)
    {
        var result = Math.DivRem((ushort)x, (ushort)7);
        return (int)result.Quotient * 31 + (int)result.Remainder;
    }

    public static int DivInt(int x)
    {
        var result = Math.DivRem((int)x, (int)(x < 0 ? -7 : 3));
        return (int)result.Quotient * 31 + (int)result.Remainder;
    }

    public static int DivUint(int x)
    {
        var result = Math.DivRem((uint)x, (uint)7);
        return (int)result.Quotient * 31 + (int)result.Remainder;
    }

    public static int DivLong(int x)
    {
        var result = Math.DivRem((long)x * 123456789L, (long)(x < 0 ? -7 : 3));
        return (int)result.Quotient * 31 + (int)result.Remainder;
    }

    public static int DivUlong(int x)
    {
        var result = Math.DivRem((ulong)x * 123456789UL, (ulong)7);
        return (int)result.Quotient * 31 + (int)result.Remainder;
    }

    public static int DivNint(int x)
    {
        var result = Math.DivRem((nint)x, (nint)(x < 0 ? -7 : 3));
        return (int)result.Quotient * 31 + (int)result.Remainder;
    }

    public static int DivNuint(int x)
    {
        var result = Math.DivRem((nuint)x, (nuint)7);
        return (int)result.Quotient * 31 + (int)result.Remainder;
    }

    public static int DivNarrowBounds(int x)
    {
        var a = Math.DivRem((sbyte)(x < 0 ? -128 : 127), (sbyte)(-1));
        var b = Math.DivRem((short)(x < 0 ? -32768 : 32767), (short)(-1));
        return ((a.Quotient * 31 + a.Remainder) * 31 + b.Quotient) * 31 + b.Remainder;
    }

    public static int DivOut(int x)
    {
        int q = Math.DivRem(x, -7, out int r);
        long a = (long)x * 1000000001L;
        long u = Math.DivRem(a, 987654321L, out long v);
        return ((q * 31 + r) * 31 + (int)u) * 31 + (int)v;
    }

    public static int DivExceptions(int x)
    {
        int h = 0;
        int r = 43;
        long s = 47;
        try { h += Math.DivRem(int.MinValue, x < 0 ? -1 : 0, out r); }
        catch (OverflowException) { h += 17; }
        catch (DivideByZeroException) { h += 19; }
        try { h += (int)Math.DivRem(long.MinValue, x < 0 ? -1L : 0L, out s); }
        catch (OverflowException) { h += 23; }
        catch (DivideByZeroException) { h += 29; }
        return h * 31 + r * 17 + (int)s;
    }

    public static int SignedProduct(int x)
    {
        long a = (long)x * 4294967296L + 17;
        long b = (long)x * -2147483649L - 31;
        long hi = Math.BigMul(a, b, out long lo);
        Span<byte> bytes = new byte[16];
        BinaryPrimitives.WriteInt128LittleEndian(bytes, Math.BigMul(a, b));
        long low = BinaryPrimitives.ReadInt64LittleEndian(bytes);
        long high = BinaryPrimitives.ReadInt64LittleEndian(bytes.Slice(8));
        if (lo != low || hi != high) return -1;
        return ((int)hi * 31 + (int)(hi >> 32)) * 31 + (int)lo + (int)(lo >> 32);
    }

    public static int UnsignedProduct(int x)
    {
        ulong a = (ulong)x * 4294967296UL + 23;
        ulong b = (ulong)(~x) * 2147483649UL + 41;
        ulong hi = Math.BigMul(a, b, out ulong lo);
        Span<byte> bytes = new byte[16];
        BinaryPrimitives.WriteUInt128LittleEndian(bytes, Math.BigMul(a, b));
        ulong low = BinaryPrimitives.ReadUInt64LittleEndian(bytes);
        ulong high = BinaryPrimitives.ReadUInt64LittleEndian(bytes.Slice(8));
        if (lo != low || hi != high) return -1;
        return ((int)hi * 31 + (int)(hi >> 32)) * 31 + (int)lo + (int)(lo >> 32);
    }

    public static int SinCos(int x)
    {
        double a = ((x & 7) - 3) * 0.125;
        var d = Math.SinCos(a);
        var f = MathF.SinCos((float)a);
        int h = (int)(d.Sin * 1000) * 31 + (int)(d.Cos * 1000);
        return (h * 31 + (int)(f.Sin * 1000)) * 31 + (int)(f.Cos * 1000);
    }

    public static int Estimates(int x)
    {
        double a = (x & 7) + 0.75;
        float b = (float)a;
        int h = Math.Abs(a * Math.ReciprocalEstimate(a) - 1.0) < 0.001 ? 1 : 0;
        if (Math.Abs(Math.Sqrt(a) * Math.ReciprocalSqrtEstimate(a) - 1.0) < 0.001) h |= 2;
        if (MathF.Abs(b * MathF.ReciprocalEstimate(b) - 1.0f) < 0.001f) h |= 4;
        if (MathF.Abs(MathF.Sqrt(b) * MathF.ReciprocalSqrtEstimate(b) - 1.0f) < 0.001f) h |= 8;
        if (Math.ReciprocalEstimate(-0.0) == double.NegativeInfinity) h |= 16;
        if (MathF.ReciprocalSqrtEstimate(-0.0f) == float.NegativeInfinity) h |= 32;
        return h;
    }

    public static int Crc32C(int x)
    {
        uint a = (uint)x;
        uint h = BitOperations.Crc32C(a, (byte)(a + 7));
        h = BitOperations.Crc32C(h, (ushort)(a - 131));
        h = BitOperations.Crc32C(h, a ^ 0x87654321u);
        ulong value = ((ulong)~a << 32) | a;
        uint wide = BitOperations.Crc32C(h, value);
        uint low = BitOperations.Crc32C(h, (uint)value);
        uint split = BitOperations.Crc32C(low, (uint)(value >> 32));
        return wide == split ? (int)wide : -1;
    }

    // No UInt64 local. The numeric path must still recognize conv.u8 and
    // the wide Crc32C overload when only the evaluation stack becomes wide.
    public static int Crc32CStack(int x)
    {
        uint a = (uint)x;
        uint h = BitOperations.Crc32C(a, (byte)(a + 7));
        h = BitOperations.Crc32C(h, (ushort)(a - 131));
        h = BitOperations.Crc32C(h, a ^ 0x87654321u);
        return (int)BitOperations.Crc32C(h, ((ulong)~a << 32) | a);
    }

    public static int SignedBits(int x)
    {
        long y = (long)x << 31;
        int h = BitOperations.IsPow2(x) ? 1 : 0;
        if (BitOperations.IsPow2(y)) h |= 2;
        if (BitOperations.IsPow2((nint)x)) h |= 4;
        h = h * 31 + BitOperations.TrailingZeroCount(x);
        h = h * 31 + BitOperations.TrailingZeroCount(y);
        return h * 31 + BitOperations.TrailingZeroCount((nint)x) - (x == 0 ? IntPtr.Size * 8 : 0);
    }

    public static int Bits64(int x)
    {
        ulong n = (ulong)x << 31;
        int h = BitOperations.IsPow2(n) ? 1 : 0;
        h = h * 31 + BitOperations.LeadingZeroCount(n);
        h = h * 31 + BitOperations.TrailingZeroCount(n);
        h = h * 31 + BitOperations.Log2(n);
        h = h * 31 + BitOperations.PopCount(n);
        h = h * 31 + (int)(BitOperations.RotateLeft(n, x - 33) >> 32);
        h = h * 31 + (int)BitOperations.RotateRight(n, x + 31);
        return h * 31 + (int)(BitOperations.RoundUpToPowerOf2(n) >> 32);
    }

    public static int NativeBits(int x)
    {
        nuint n = (uint)x;
        int h = BitOperations.IsPow2(n) ? 1 : 0;
        h = h * 31 + BitOperations.LeadingZeroCount(n) - UIntPtr.Size * 8;
        h = h * 31 + BitOperations.TrailingZeroCount(n) - (n == 0 ? UIntPtr.Size * 8 : 0);
        h = h * 31 + BitOperations.Log2(n);
        h = h * 31 + BitOperations.PopCount(n);
        h = h * 31 + (int)BitOperations.RotateRight(BitOperations.RotateLeft(n, x), x);
        return h * 31 + (int)BitOperations.RoundUpToPowerOf2(n);
    }

    public static int DoubleMath(int x)
    {
        double a = (x & 7) * 0.03125 + 0.125;
        int h = x;
        h = h * 31 + (int)(double.Sin(a) * 1000);
        h = h * 31 + (int)(double.Cos(a) * 1000);
        h = h * 31 + (int)(double.Tan(a) * 1000);
        h = h * 31 + (int)(double.Asin(a) * 1000);
        h = h * 31 + (int)(double.Acos(a) * 1000);
        h = h * 31 + (int)(double.Atan(a) * 1000);
        h = h * 31 + (int)(double.Atan2(a, -1.5) * 1000);
        h = h * 31 + (int)(double.Sinh(a) * 1000);
        h = h * 31 + (int)(double.Cosh(a) * 1000);
        h = h * 31 + (int)(double.Tanh(a) * 1000);
        h = h * 31 + (int)(double.Asinh(a) * 1000);
        h = h * 31 + (int)(double.Acosh(a + 1.125) * 1000);
        h = h * 31 + (int)(double.Atanh(a) * 1000);
        h = h * 31 + (int)(double.Cbrt(-a) * 1000);
        h = h * 31 + (int)(double.Exp(a) * 1000);
        h = h * 31 + (int)(double.Log(a) * 1000);
        h = h * 31 + (int)(double.Log(a, 3.5) * 1000);
        h = h * 31 + (int)(double.Log10(a) * 1000);
        h = h * 31 + (int)(double.Log2(a) * 1000);
        h = h * 31 + (int)(double.Pow(a, 1.25) * 1000);
        h = h * 31 + (int)(double.Sqrt(a) * 1000);
        h = h * 31 + (int)(double.FusedMultiplyAdd(a, -1.25, 0.5) * 1000);
        h = h * 31 + (int)(double.Ieee754Remainder(1.125, a) * 1000);
        h = h * 31 + (int)(double.ScaleB(a, (x & 7) - 4) * 1000);
        h = h * 31 + (int)(double.ILogB(a) * 1000);
        h = h * 31 + (int)(double.Hypot(a, 0.75) * 1000);
        h = h * 31 + (int)(double.MultiplyAddEstimate(a, -1.25, 0.5) * 1000);
        var pair = double.SinCos(a);
        return (h * 31 + (int)(pair.Sin * 1000)) * 31 + (int)(pair.Cos * 1000);
    }

    public static int DoubleBounds(int x)
    {
        double a = (x & 7) * 0.03125 + 0.125;
        int h = x;
        h = h * 31 + (int)(double.Abs(-a) * 1000);
        h = h * 31 + (int)(double.CopySign(a, -0.0) * 1000);
        h = h * 31 + (int)(double.Min(a, -a) * 1000);
        h = h * 31 + (int)(double.Max(-a, a) * 1000);
        h = h * 31 + (int)(double.MinMagnitude(a, -a) * 1000);
        h = h * 31 + (int)(double.MaxMagnitude(-a, a) * 1000);
        h = h * 31 + (int)(double.MinMagnitudeNumber(a, double.NaN) * 1000);
        h = h * 31 + (int)(double.MaxMagnitudeNumber(double.NaN, -a) * 1000);
        h = h * 31 + (int)(double.MinNumber(-a, double.NaN) * 1000);
        h = h * 31 + (int)(double.MaxNumber(double.NaN, a) * 1000);
        h = h * 31 + (int)(double.Sign(-a) * 1000);
        h = h * 31 + (int)(double.Clamp(a, 0.15, 0.28) * 1000);
        h = h * 31 + (int)(double.Floor(-a) * 1000);
        h = h * 31 + (int)(double.Ceiling(a) * 1000);
        h = h * 31 + (int)(double.Truncate(-a) * 1000);
        h = h * 31 + (int)(double.Round(1.5 + a) * 1000);
        h = h * 31 + (int)(double.Round(a, 1) * 1000);
        h = h * 31 + (int)(double.Round(-0.5, MidpointRounding.AwayFromZero) * 1000);
        h = h * 31 + (int)(double.Round(a, 2, MidpointRounding.ToZero) * 1000);
        if (double.BitIncrement(a) > a && double.BitDecrement(a) < a) h += 7;
        if (double.Abs(a * double.ReciprocalEstimate(a) - 1) < 0.001) h += 11;
        if (double.Abs(double.Sqrt(a) * double.ReciprocalSqrtEstimate(a) - 1) < 0.001) h += 13;
        return h;
    }

    public static int DoubleClassification(int x)
    {
        int h = x;
        for (int i = 0; i < 10; ++i)
        {
            double a = i == 0 ? double.NaN : i == 1 ? double.PositiveInfinity : i == 2 ? double.NegativeInfinity :
                i == 3 ? double.Epsilon : i == 4 ? -0.0 : i == 5 ? 0.25 : i == 6 ? -3 :
                i == 7 ? 0 : i == 8 ? 16 : x;
            int flags = 0;
            if (double.IsFinite(a)) flags |= 1;
            if (double.IsInfinity(a)) flags |= 2;
            if (double.IsNaN(a)) flags |= 4;
            if (double.IsInteger(a)) flags |= 8;
            if (double.IsEvenInteger(a)) flags |= 16;
            if (double.IsOddInteger(a)) flags |= 32;
            if (double.IsNegative(a)) flags |= 64;
            if (double.IsPositive(a)) flags |= 128;
            if (double.IsPositiveInfinity(a)) flags |= 256;
            if (double.IsNegativeInfinity(a)) flags |= 512;
            if (double.IsNormal(a)) flags |= 1024;
            if (double.IsSubnormal(a)) flags |= 2048;
            if (double.IsRealNumber(a)) flags |= 4096;
            if (double.IsPow2(a)) flags |= 8192;
            h = h * 31 + flags;
        }
        return h;
    }

    public static int SingleMath(int x)
    {
        float a = (x & 7) * 0.03125f + 0.125f;
        int h = x;
        h = h * 31 + (int)(float.Sin(a) * 1000);
        h = h * 31 + (int)(float.Cos(a) * 1000);
        h = h * 31 + (int)(float.Tan(a) * 1000);
        h = h * 31 + (int)(float.Asin(a) * 1000);
        h = h * 31 + (int)(float.Acos(a) * 1000);
        h = h * 31 + (int)(float.Atan(a) * 1000);
        h = h * 31 + (int)(float.Atan2(a, -1.5f) * 1000);
        h = h * 31 + (int)(float.Sinh(a) * 1000);
        h = h * 31 + (int)(float.Cosh(a) * 1000);
        h = h * 31 + (int)(float.Tanh(a) * 1000);
        h = h * 31 + (int)(float.Asinh(a) * 1000);
        h = h * 31 + (int)(float.Acosh(a + 1.125f) * 1000);
        h = h * 31 + (int)(float.Atanh(a) * 1000);
        h = h * 31 + (int)(float.Cbrt(-a) * 1000);
        h = h * 31 + (int)(float.Exp(a) * 1000);
        h = h * 31 + (int)(float.Log(a) * 1000);
        h = h * 31 + (int)(float.Log(a, 3.5f) * 1000);
        h = h * 31 + (int)(float.Log10(a) * 1000);
        h = h * 31 + (int)(float.Log2(a) * 1000);
        h = h * 31 + (int)(float.Pow(a, 1.25f) * 1000);
        h = h * 31 + (int)(float.Sqrt(a) * 1000);
        h = h * 31 + (int)(float.FusedMultiplyAdd(a, -1.25f, 0.5f) * 1000);
        h = h * 31 + (int)(float.Ieee754Remainder(1.125f, a) * 1000);
        h = h * 31 + (int)(float.ScaleB(a, (x & 7) - 4) * 1000);
        h = h * 31 + (int)(float.ILogB(a) * 1000);
        h = h * 31 + (int)(float.Hypot(a, 0.75f) * 1000);
        h = h * 31 + (int)(float.MultiplyAddEstimate(a, -1.25f, 0.5f) * 1000);
        var pair = float.SinCos(a);
        return (h * 31 + (int)(pair.Sin * 1000)) * 31 + (int)(pair.Cos * 1000);
    }

    public static int SingleBounds(int x)
    {
        float a = (x & 7) * 0.03125f + 0.125f;
        int h = x;
        h = h * 31 + (int)(float.Abs(-a) * 1000);
        h = h * 31 + (int)(float.CopySign(a, -0.0f) * 1000);
        h = h * 31 + (int)(float.Min(a, -a) * 1000);
        h = h * 31 + (int)(float.Max(-a, a) * 1000);
        h = h * 31 + (int)(float.MinMagnitude(a, -a) * 1000);
        h = h * 31 + (int)(float.MaxMagnitude(-a, a) * 1000);
        h = h * 31 + (int)(float.MinMagnitudeNumber(a, float.NaN) * 1000);
        h = h * 31 + (int)(float.MaxMagnitudeNumber(float.NaN, -a) * 1000);
        h = h * 31 + (int)(float.MinNumber(-a, float.NaN) * 1000);
        h = h * 31 + (int)(float.MaxNumber(float.NaN, a) * 1000);
        h = h * 31 + (int)(float.Sign(-a) * 1000);
        h = h * 31 + (int)(float.Clamp(a, 0.15f, 0.28f) * 1000);
        h = h * 31 + (int)(float.Floor(-a) * 1000);
        h = h * 31 + (int)(float.Ceiling(a) * 1000);
        h = h * 31 + (int)(float.Truncate(-a) * 1000);
        h = h * 31 + (int)(float.Round(1.5f + a) * 1000);
        h = h * 31 + (int)(float.Round(a, 1) * 1000);
        h = h * 31 + (int)(float.Round(-0.5f, MidpointRounding.AwayFromZero) * 1000);
        h = h * 31 + (int)(float.Round(a, 2, MidpointRounding.ToZero) * 1000);
        if (float.BitIncrement(a) > a && float.BitDecrement(a) < a) h += 7;
        if (float.Abs(a * float.ReciprocalEstimate(a) - 1) < 0.001f) h += 11;
        if (float.Abs(float.Sqrt(a) * float.ReciprocalSqrtEstimate(a) - 1) < 0.001f) h += 13;
        return h;
    }

    public static int SingleClassification(int x)
    {
        int h = x;
        for (int i = 0; i < 10; ++i)
        {
            float a = i == 0 ? float.NaN : i == 1 ? float.PositiveInfinity : i == 2 ? float.NegativeInfinity :
                i == 3 ? float.Epsilon : i == 4 ? -0.0f : i == 5 ? 0.25f : i == 6 ? -3 :
                i == 7 ? 0 : i == 8 ? 16 : x;
            int flags = 0;
            if (float.IsFinite(a)) flags |= 1;
            if (float.IsInfinity(a)) flags |= 2;
            if (float.IsNaN(a)) flags |= 4;
            if (float.IsInteger(a)) flags |= 8;
            if (float.IsEvenInteger(a)) flags |= 16;
            if (float.IsOddInteger(a)) flags |= 32;
            if (float.IsNegative(a)) flags |= 64;
            if (float.IsPositive(a)) flags |= 128;
            if (float.IsPositiveInfinity(a)) flags |= 256;
            if (float.IsNegativeInfinity(a)) flags |= 512;
            if (float.IsNormal(a)) flags |= 1024;
            if (float.IsSubnormal(a)) flags |= 2048;
            if (float.IsRealNumber(a)) flags |= 4096;
            if (float.IsPow2(a)) flags |= 8192;
            h = h * 31 + flags;
        }
        return h;
    }
}
