using System;
using H = System.Half;
using static System.BitConverter;

public static class Math24Cases
{
    public static int Classify(int x)
    {
        H a = UInt16BitsToHalf((ushort)(x == 1 ? 1 : x == -1 ? 0x8000 : x == 0 ? 0x400 :
                                         x < 0 ? 0xfc00 : 0x7e35));
        return (H.IsFinite(a) ? 1 : 0) | (H.IsNaN(a) ? 2 : 0) | (H.IsNormal(a) ? 4 : 0) |
               (H.IsSubnormal(a) ? 8 : 0) | (H.IsInfinity(a) ? 16 : 0) |
               (H.IsPositiveInfinity(a) ? 32 : 0) | (H.IsNegativeInfinity(a) ? 64 : 0) |
               (H.IsPositive(a) ? 128 : 0) | (H.IsNegative(a) ? 256 : 0) |
               (H.IsRealNumber(a) ? 512 : 0) | (H.IsPow2(a) ? 1024 : 0);
    }

    public static int Integers(int x)
    {
        H a = (H)((x % 17) * 0.5f);
        return (H.IsInteger(a) ? 1 : 0) | (H.IsOddInteger(a) ? 2 : 0) |
               (H.IsEvenInteger(a) ? 4 : 0) | (H.Sign(a) << 3) ^ (H.ILogB(a) * 31);
    }

    public static int Adjacent(int x)
    {
        H a = x == 1 ? H.PositiveInfinity : x == -1 ? H.NegativeInfinity :
              x < 0 ? H.NegativeZero : x > 0 ? H.NaN : H.Zero;
        return (HalfToUInt16Bits(H.BitIncrement(a)) << 16) | HalfToUInt16Bits(H.BitDecrement(a));
    }

    public static int AdjacentFinite(int x)
    {
        H a = x == 1 ? H.MaxValue : x == -1 ? H.MinValue :
              x < 0 ? -H.Epsilon : x > 0 ? H.Epsilon : H.One;
        return (HalfToUInt16Bits(H.BitIncrement(a)) << 16) | HalfToUInt16Bits(H.BitDecrement(a));
    }

    public static int Constants(int x)
    {
        return HalfToUInt16Bits(H.Pi) * x + HalfToUInt16Bits(H.Tau) * 7 +
               HalfToUInt16Bits(H.E) * 19 + HalfToUInt16Bits(H.NegativeOne) * 31 +
               HalfToUInt16Bits(H.MultiplicativeIdentity);
    }

    public static int Comparisons(int x)
    {
        H a = x == -1 ? H.NaN : x == 0 ? H.NegativeZero : (H)(float)(x % 13);
        H b = H.Zero;
        return (a == b ? 1 : 0) | (a != b ? 2 : 0) | (a < b ? 4 : 0) |
               (a <= b ? 8 : 0) | (a > b ? 16 : 0) | (a >= b ? 32 : 0);
    }

    public static int Arithmetic(int x)
    {
        H a = (H)((x % 37) + 0.75f);
        H b = (H)2.25f;
        H sum = +a + b;
        H difference = -a - b;
        ++sum;
        --difference;
        return (HalfToUInt16Bits(sum * difference) << 16) ^ HalfToUInt16Bits(a / b) ^
               (HalfToUInt16Bits(a % b) * 397);
    }

    public static int RoundValues(int x)
    {
        H a = (H)((x % 17) + 0.5f);
        return HalfToUInt16Bits(H.Round(a)) + HalfToUInt16Bits(H.Round(a, 1)) * 7 +
               HalfToUInt16Bits(H.Round(a, MidpointRounding.AwayFromZero)) * 13 +
               HalfToUInt16Bits(H.Round(a, 0, MidpointRounding.ToNegativeInfinity)) * 31;
    }

    public static int RoundBoundaries(int x)
    {
        H a = (H)((x % 19) + 0.25f);
        return HalfToUInt16Bits(H.Floor(a)) + HalfToUInt16Bits(H.Ceiling(a)) * 13 +
               HalfToUInt16Bits(H.Truncate(a)) * 31;
    }

    public static int SignBits(int x)
    {
        H a = UInt16BitsToHalf((ushort)(x ^ 0xfe01));
        return (HalfToUInt16Bits(H.Abs(a)) << 16) | HalfToUInt16Bits(H.CopySign(a, H.NegativeOne));
    }

    public static int Extrema(int x)
    {
        H a = x == -1 ? H.NaN : x == 0 ? H.NegativeZero : (H)(float)(x % 13);
        H b = x == 0 ? H.Zero : (H)1f;
        return HalfToUInt16Bits(H.Min(a, b)) +
               HalfToUInt16Bits(H.Max(a, b)) * 7 +
               HalfToUInt16Bits(H.MinNative(a, b)) * 31 +
               HalfToUInt16Bits(H.MaxNative(a, b)) * 131;
    }

    public static int Magnitude(int x)
    {
        H a = x == -1 ? H.NaN : x == 0 ? H.NegativeZero : (H)(float)(x % 13);
        H b = x == 0 ? H.Zero : (H)1f;
        return HalfToUInt16Bits(H.MinMagnitude(a, b)) +
               HalfToUInt16Bits(H.MaxMagnitude(a, b)) * 7 +
               HalfToUInt16Bits(H.MinNumber(a, b)) * 31 +
               HalfToUInt16Bits(H.MaxNumber(a, b)) * 131 +
               HalfToUInt16Bits(H.MinMagnitudeNumber(a, b)) * 397 +
               HalfToUInt16Bits(H.MaxMagnitudeNumber(a, b)) * 601;
    }

    public static int ClampValues(int x)
    {
        H a = x == -1 ? H.NaN : x == 0 ? H.NegativeZero : (H)(float)(x % 13);
        return HalfToUInt16Bits(H.Clamp(a, H.NegativeOne, H.One)) +
               HalfToUInt16Bits(H.ClampNative(a, H.NegativeOne, H.One)) * 7;
    }

    public static int Linear(int x)
    {
        H a = (H)((x % 7) * 0.125f);
        H b = (H)2f;
        return HalfToUInt16Bits(H.Lerp(a, b, (H)0.25f)) +
               HalfToUInt16Bits(H.FusedMultiplyAdd(a, b, H.One)) * 7 +
               HalfToUInt16Bits(H.MultiplyAddEstimate(a, b, H.NegativeOne)) * 31 +
               HalfToUInt16Bits(H.Ieee754Remainder(a, b)) * 131;
    }

    public static int Exponentials(int x)
    {
        H a = (H)((x % 7) * 0.125f);
        return HalfToUInt16Bits(H.Exp(a)) +
               HalfToUInt16Bits(H.Exp2(a)) * 7 +
               HalfToUInt16Bits(H.Exp10(a)) * 31 +
               HalfToUInt16Bits(H.ExpM1(a)) * 131 +
               HalfToUInt16Bits(H.Exp2M1(a)) * 397 +
               HalfToUInt16Bits(H.Exp10M1(a)) * 601;
    }

    public static int Logarithms(int x)
    {
        H a = (H)(1.5f + (x % 7) * 0.125f);
        H b = (H)2f;
        return HalfToUInt16Bits(H.Log(a)) +
               HalfToUInt16Bits(H.Log(a, b)) * 7 +
               HalfToUInt16Bits(H.Log2(a)) * 31 +
               HalfToUInt16Bits(H.Log10(a)) * 131;
    }

    public static int PlusOne(int x)
    {
        H a = (H)((x % 7) * 0.125f);
        return HalfToUInt16Bits(H.LogP1(a)) +
               HalfToUInt16Bits(H.Log2P1(a)) * 7 +
               HalfToUInt16Bits(H.Log10P1(a)) * 31;
    }

    public static int Powers(int x)
    {
        H a = (H)(1.5f + (x % 7) * 0.125f);
        H b = (H)2f;
        return HalfToUInt16Bits(H.Pow(a, b)) +
               HalfToUInt16Bits(H.RootN(a, 3)) * 7 +
               HalfToUInt16Bits(H.ScaleB(a, x % 5)) * 31 +
               HalfToUInt16Bits(H.Hypot(a, b)) * 131 +
               HalfToUInt16Bits(H.Cbrt(a)) * 397 +
               HalfToUInt16Bits(H.Sqrt(a)) * 601;
    }

    public static int Reciprocal(int x)
    {
        H a = (H)(x < 0 ? 4f : 1f);
        return HalfToUInt16Bits(H.ReciprocalEstimate(a)) +
               HalfToUInt16Bits(H.ReciprocalSqrtEstimate(a)) * 7;
    }

    public static int Trigonometry(int x)
    {
        H a = (H)((x % 7) * 0.125f);
        return HalfToUInt16Bits(H.Cos(a)) +
               HalfToUInt16Bits(H.Sin(a)) * 7 +
               HalfToUInt16Bits(H.Tan(a)) * 31 +
               HalfToUInt16Bits(H.DegreesToRadians(a)) * 131 +
               HalfToUInt16Bits(H.RadiansToDegrees(a)) * 397;
    }

    public static int Turns(int x)
    {
        H a = (H)((x % 7) * 0.125f);
        return HalfToUInt16Bits(H.CosPi(a)) +
               HalfToUInt16Bits(H.SinPi(a)) * 7 +
               HalfToUInt16Bits(H.TanPi(a)) * 31;
    }

    public static int Arc(int x)
    {
        H a = (H)((x % 7) * 0.125f);
        H b = (H)2f;
        return HalfToUInt16Bits(H.Acos(a)) +
               HalfToUInt16Bits(H.Asin(a)) * 7 +
               HalfToUInt16Bits(H.Atan(a)) * 31 +
               HalfToUInt16Bits(H.Atan2(a, b)) * 131;
    }

    public static int ArcTurns(int x)
    {
        H a = (H)((x % 7) * 0.125f);
        H b = (H)2f;
        return HalfToUInt16Bits(H.AcosPi(a)) +
               HalfToUInt16Bits(H.AsinPi(a)) * 7 +
               HalfToUInt16Bits(H.AtanPi(a)) * 31 +
               HalfToUInt16Bits(H.Atan2Pi(a, b)) * 131;
    }

    public static int Hyperbolic(int x)
    {
        H a = (H)((x % 7) * 0.125f);
        H b = (H)2f;
        return HalfToUInt16Bits(H.Sinh(a)) +
               HalfToUInt16Bits(H.Cosh(a)) * 7 +
               HalfToUInt16Bits(H.Tanh(a)) * 31 +
               HalfToUInt16Bits(H.Asinh(a)) * 131 +
               HalfToUInt16Bits(H.Acosh(b)) * 397 +
               HalfToUInt16Bits(H.Atanh(a)) * 601;
    }

    public static int ByteInputs(int x)
    {
        return HalfToUInt16Bits((H)(byte)x) +
               HalfToUInt16Bits((H)(sbyte)x) * 7 +
               HalfToUInt16Bits((H)(char)x) * 31;
    }

    public static int ShortInputs(int x)
    {
        return HalfToUInt16Bits((H)(short)x) +
               HalfToUInt16Bits((H)(ushort)x) * 7;
    }

    public static int IntInputs(int x)
    {
        return HalfToUInt16Bits((H)(int)x) +
               HalfToUInt16Bits((H)(uint)x) * 7 +
               HalfToUInt16Bits((H)(nint)x) * 31 +
               HalfToUInt16Bits((H)(nuint)x) * 131;
    }

    public static int LongInputs(int x)
    {
        return HalfToUInt16Bits((H)(long)x) +
               HalfToUInt16Bits((H)(ulong)x) * 7;
    }

    public static int ByteOutputs(int x)
    {
        H a = (H)((x % 2999) - 0.75f);
        return (int)(byte)a +
               (int)(sbyte)a * 7 +
               (int)(char)a * 31;
    }

    public static int CheckedByteOutputs(int x)
    {
        H a = (H)(5.75f + x % 6);
        return (int)checked((byte)a) +
               (int)checked((sbyte)a) * 7 +
               (int)checked((char)a) * 31;
    }

    public static int ShortOutputs(int x)
    {
        H a = (H)((x % 2999) - 0.75f);
        return (int)(short)a +
               (int)(ushort)a * 7;
    }

    public static int CheckedShortOutputs(int x)
    {
        H a = (H)(5.75f + x % 6);
        return (int)checked((short)a) +
               (int)checked((ushort)a) * 7;
    }

    public static int IntOutputs(int x)
    {
        H a = (H)((x % 2999) - 0.75f);
        return (int)(int)a +
               (int)(uint)a * 7 +
               (int)(nint)a * 31 +
               (int)(nuint)a * 131;
    }

    public static int CheckedIntOutputs(int x)
    {
        H a = (H)(5.75f + x % 6);
        return (int)checked((int)a) +
               (int)checked((uint)a) * 7 +
               (int)checked((nint)a) * 31 +
               (int)checked((nuint)a) * 131;
    }

    public static int LongOutputs(int x)
    {
        H a = (H)((x % 2999) - 0.75f);
        return (int)(long)a +
               (int)(ulong)a * 7;
    }

    public static int CheckedLongOutputs(int x)
    {
        H a = (H)(5.75f + x % 6);
        return (int)checked((long)a) +
               (int)checked((ulong)a) * 7;
    }

    public static int WideOutputs(int x)
    {
        H a = (H)((x % 2999) - 0.75f);
        return (int)(Int128)a +
               (int)(UInt128)a * 7;
    }

    public static int CheckedWideOutputs(int x)
    {
        H a = (H)(5.75f + x % 6);
        return (int)checked((Int128)a) +
               (int)checked((UInt128)a) * 7;
    }

    public static int DoubleInput(int x)
    {
        double a = 1.00048828125 + (x % 13) * 1e-10;
        double b = -2.98023223876953125e-8 + (x % 7) * 1e-16;
        return (HalfToUInt16Bits((H)a) << 16) | HalfToUInt16Bits((H)b);
    }

    public static int CheckedFailures(int x)
    {
        H a = x == 0 ? H.NaN : x == -1 ? H.NegativeInfinity : x == 1 ? H.PositiveInfinity :
              x < 0 ? (H)(-1.5f) : H.MaxValue;
        int flags = 0;
        try { flags += checked((byte)a); }
        catch (OverflowException) { flags |= 1; }
        try { flags += checked((short)a); }
        catch (OverflowException) { flags |= 2; }
        try { flags += (int)checked((Int128)a); }
        catch (OverflowException) { flags |= 4; }
        try { flags += (int)checked((UInt128)a); }
        catch (OverflowException) { flags |= 8; }
        return flags;
    }

    public static int NonFiniteCasts(int x)
    {
        H a = x == 0 ? H.NaN : x == -1 ? H.NegativeInfinity : x == 1 ? H.PositiveInfinity :
              x < 0 ? H.MinValue : H.MaxValue;
        return (int)(Int128)a + 7 * (int)(UInt128)a + 31 * (int)a + 131 * (int)(ulong)a;
    }

    public static int InvalidOperations(int x)
    {
        H a = (H)((x % 7) + 0.25f);
        int flags = 0;
        try { flags += H.Sign(H.NaN); }
        catch (ArithmeticException) { flags |= 1; }
        try { flags += HalfToUInt16Bits(H.Round(a, 7)); }
        catch (ArgumentOutOfRangeException) { flags |= 2; }
        try { flags += HalfToUInt16Bits(H.Round(a, (MidpointRounding)99)); }
        catch (ArgumentException) { flags |= 4; }
        try { flags += HalfToUInt16Bits(H.Clamp(a, H.One, H.Zero)); }
        catch (ArgumentException) { flags |= 8; }
        return flags;
    }
}
