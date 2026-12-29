using System;
using N = System.Runtime.InteropServices.NFloat;

public static class NativeFloat25Cases
{
    public static int Classification(int x)
    {
        N a = x == 0 ? N.NegativeZero : x == 1 ? N.Epsilon : x == -1 ? N.NaN :
              x < 0 ? N.NegativeInfinity : N.PositiveInfinity;
        return (N.IsFinite(a) ? 1 : 0) | (N.IsNaN(a) ? 2 : 0) | (N.IsNormal(a) ? 4 : 0) |
               (N.IsSubnormal(a) ? 8 : 0) | (N.IsInfinity(a) ? 16 : 0) |
               (N.IsPositiveInfinity(a) ? 32 : 0) | (N.IsNegativeInfinity(a) ? 64 : 0) |
               (N.IsPositive(a) ? 128 : 0) | (N.IsNegative(a) ? 256 : 0) |
               (N.IsRealNumber(a) ? 512 : 0) | (N.IsPow2(a) ? 1024 : 0);
    }

    public static int Constants(int x)
    {
        int flags = N.Size == IntPtr.Size ? 1 : 0;
        return flags + (int)(N.E * 100) + 7 * (int)(N.Tau * 100) +
               (int)(N.Pi * 100) * 31 + (N.MaxValue > 0 ? 128 : 0) +
               (N.MinValue < 0 ? 256 : 0) + x % 7;
    }

    public static int TargetPrecision(int x)
    {
        N a = N.ScaleB((N)1, x % 11);
        N distance = N.BitIncrement(a) - a;
        int precision = N.ILogB(a) - N.ILogB(distance);
        return precision + (IntPtr.Size == 4 ? 29 : 0) + N.ILogB(a);
    }

    public static int InvalidInputs(int x)
    {
        N a = (x % 5) + 0.25f;
        int flags = 0;
        try { flags += N.Sign(N.NaN); }
        catch (ArithmeticException) { flags |= 1; }
        try { flags += (int)N.Round(a, 16); }
        catch (ArgumentOutOfRangeException) { flags |= 2; }
        try { flags += (int)N.Round(a, (MidpointRounding)7); }
        catch (ArgumentException) { flags |= 4; }
        try { flags += (int)N.Clamp(a, 1, 0); }
        catch (ArgumentException) { flags |= 8; }
        return flags;
    }

    public static int Adjacent(int x)
    {
        N a = x == 0 ? N.NegativeZero : x == 1 ? N.MaxValue : x == -1 ? N.MinValue :
              x < 0 ? -N.Epsilon : N.Epsilon;
        N less = N.BitDecrement(a);
        N more = N.BitIncrement(a);
        return (less < a ? 1 : 0) + (more > a ? 2 : 0) + (less == 0 ? 4 : 0) +
               (more == 0 ? 8 : 0) + (N.IsInfinity(more) ? 16 : 0) + (N.IsInfinity(less) ? 32 : 0);
    }

    public static int Arithmetic(int x)
    {
        N a = (N)((x % 31) + 0.5);
        N b = 2.25f;
        N sum = +a + b;
        N difference = -a - b;
        ++sum;
        --difference;
        return (int)(sum * difference) + (int)(a / b * 10) * 7 + (int)(a % b * 10) * 31;
    }

    public static int Comparisons(int x)
    {
        N a = x == 0 ? N.NaN : x == 1 ? N.NegativeZero : (N)(x % 13);
        N b = 0;
        return (a == b ? 1 : 0) | (a != b ? 2 : 0) | (a < b ? 4 : 0) |
               (a <= b ? 8 : 0) | (a > b ? 16 : 0) | (a >= b ? 32 : 0);
    }

    public static int Integers(int x)
    {
        N a = (x % 19) * 0.5f;
        return (N.IsInteger(a) ? 1 : 0) | (N.IsOddInteger(a) ? 2 : 0) |
               (N.IsEvenInteger(a) ? 4 : 0) | (N.Sign(a) << 3) ^ (N.ILogB(a) * 31);
    }

    public static int RoundValues(int x)
    {
        N a = (x % 19) + 0.5f;
        return (int)N.Round(a) + (int)(N.Round(a, 1) * 10) * 7 +
               (int)N.Round(a, MidpointRounding.AwayFromZero) * 13 +
               (int)N.Round(a, 0, MidpointRounding.ToNegativeInfinity) * 31;
    }

    public static int Extrema(int x)
    {
        N a = x == -1 ? N.NaN : x == 0 ? N.NegativeZero : (N)(x % 13);
        N b = x == 0 ? 0f : 1f;
        return (int)N.Round(N.Min(a, b) * 37) +
               (int)N.Round(N.Max(a, b) * 37) * 7 +
               (int)N.Round(N.MinNative(a, b) * 37) * 31 +
               (int)N.Round(N.MaxNative(a, b) * 37) * 131;
    }

    public static int Magnitude(int x)
    {
        N a = x == -1 ? N.NaN : x == 0 ? N.NegativeZero : (N)(x % 13);
        N b = x == 0 ? 0f : 1f;
        return (int)N.Round(N.MinMagnitude(a, b) * 37) +
               (int)N.Round(N.MaxMagnitude(a, b) * 37) * 7 +
               (int)N.Round(N.MinNumber(a, b) * 37) * 31 +
               (int)N.Round(N.MaxNumber(a, b) * 37) * 131 +
               (int)N.Round(N.MinMagnitudeNumber(a, b) * 37) * 397 +
               (int)N.Round(N.MaxMagnitudeNumber(a, b) * 37) * 601;
    }

    public static int ClampValues(int x)
    {
        N a = x == -1 ? N.NaN : x == 0 ? N.NegativeZero : (N)(x % 13);
        N b = x == 0 ? 0f : 1f;
        return (int)N.Round(N.Clamp(a, -b, b) * 37) +
               (int)N.Round(N.ClampNative(a, -b, b) * 37) * 7;
    }

    public static int Linear(int x)
    {
        N a = (x % 7) * 0.125f;
        N b = 2f;
        return (int)N.Round(N.Lerp(a, b, 0.25f) * 37) +
               (int)N.Round(N.FusedMultiplyAdd(a, b, 1) * 37) * 7 +
               (int)N.Round(N.MultiplyAddEstimate(a, b, -1) * 37) * 31 +
               (int)N.Round(N.Ieee754Remainder(a, b) * 37) * 131;
    }

    public static int Exponentials(int x)
    {
        N a = (x % 7) * 0.125f;
        return (int)N.Round(N.Exp(a) * 37) +
               (int)N.Round(N.Exp2(a) * 37) * 7 +
               (int)N.Round(N.Exp10(a) * 37) * 31 +
               (int)N.Round(N.ExpM1(a) * 37) * 131 +
               (int)N.Round(N.Exp2M1(a) * 37) * 397 +
               (int)N.Round(N.Exp10M1(a) * 37) * 601;
    }

    public static int Logarithms(int x)
    {
        N a = 1.5f + (x % 7) * 0.125f;
        N b = 2f;
        return (int)N.Round(N.Log(a) * 37) +
               (int)N.Round(N.Log(a, b) * 37) * 7 +
               (int)N.Round(N.Log2(a) * 37) * 31 +
               (int)N.Round(N.Log10(a) * 37) * 131;
    }

    public static int PlusOne(int x)
    {
        N a = (x % 7) * 0.125f;
        return (int)N.Round(N.LogP1(a) * 37) +
               (int)N.Round(N.Log2P1(a) * 37) * 7 +
               (int)N.Round(N.Log10P1(a) * 37) * 31;
    }

    public static int Powers(int x)
    {
        N a = 1.5f + (x % 7) * 0.125f;
        N b = 2f;
        return (int)N.Round(N.Pow(a, b) * 37) +
               (int)N.Round(N.RootN(a, 3) * 37) * 7 +
               (int)N.Round(N.ScaleB(a, x % 5) * 37) * 31 +
               (int)N.Round(N.Hypot(a, b) * 37) * 131 +
               (int)N.Round(N.Cbrt(a) * 37) * 397 +
               (int)N.Round(N.Sqrt(a) * 37) * 601;
    }

    public static int Reciprocal(int x)
    {
        N a = x < 0 ? 4f : 1f;
        return (int)N.Round(N.ReciprocalEstimate(a) * 16) +
               (int)N.Round(N.ReciprocalSqrtEstimate(a) * 16) * 7;
    }

    public static int Trigonometry(int x)
    {
        N a = (x % 7) * 0.125f;
        return (int)N.Round(N.Cos(a) * 37) +
               (int)N.Round(N.Sin(a) * 37) * 7 +
               (int)N.Round(N.Tan(a) * 37) * 31 +
               (int)N.Round(N.DegreesToRadians(a) * 37) * 131 +
               (int)N.Round(N.RadiansToDegrees(a) * 37) * 397;
    }

    public static int Turns(int x)
    {
        N a = (x % 7) * 0.125f;
        return (int)N.Round(N.CosPi(a) * 37) +
               (int)N.Round(N.SinPi(a) * 37) * 7 +
               (int)N.Round(N.TanPi(a) * 37) * 31;
    }

    public static int Arc(int x)
    {
        N a = (x % 7) * 0.125f;
        N b = 2f;
        return (int)N.Round(N.Acos(a) * 37) +
               (int)N.Round(N.Asin(a) * 37) * 7 +
               (int)N.Round(N.Atan(a) * 37) * 31 +
               (int)N.Round(N.Atan2(a, b) * 37) * 131;
    }

    public static int ArcTurns(int x)
    {
        N a = (x % 7) * 0.125f;
        N b = 2f;
        return (int)N.Round(N.AcosPi(a) * 37) +
               (int)N.Round(N.AsinPi(a) * 37) * 7 +
               (int)N.Round(N.AtanPi(a) * 37) * 31 +
               (int)N.Round(N.Atan2Pi(a, b) * 37) * 131;
    }

    public static int Hyperbolic(int x)
    {
        N a = (x % 7) * 0.125f;
        N b = 2f;
        return (int)N.Round(N.Sinh(a) * 37) +
               (int)N.Round(N.Cosh(a) * 37) * 7 +
               (int)N.Round(N.Tanh(a) * 37) * 31 +
               (int)N.Round(N.Asinh(a) * 37) * 131 +
               (int)N.Round(N.Acosh(b) * 37) * 397 +
               (int)N.Round(N.Atanh(a) * 37) * 601;
    }

    public static int Rounding(int x)
    {
        N a = (x % 7) * 0.125f;
        N b = 2f;
        return (int)N.Round(N.Floor(a) * 37) +
               (int)N.Round(N.Ceiling(a) * 37) * 7 +
               (int)N.Round(N.Truncate(a) * 37) * 31 +
               (int)N.Round(N.Abs(a) * 37) * 131 +
               (int)N.Round(N.CopySign(a, b) * 37) * 397;
    }

    public static int FloatCasts(int x)
    {
        N a = (N)((x % 233) * 0.5);
        N b = (Half)((x % 73) + 0.25f);
        return (int)((double)a * 8) + (int)((float)b * 4) + BitConverter.HalfToUInt16Bits((Half)a);
    }

    public static int ByteInputs(int x)
    {
        return (int)((N)(byte)x) +
               (int)((N)(sbyte)x) * 7 +
               (int)((N)(char)x) * 31;
    }

    public static int ShortInputs(int x)
    {
        return (int)((N)(short)x) +
               (int)((N)(ushort)x) * 7;
    }

    public static int IntInputs(int x)
    {
        return (int)((N)(int)x) +
               (int)((N)(uint)x) * 7 +
               (int)((N)(nint)x) * 31 +
               (int)((N)(nuint)x) * 131;
    }

    public static int LongInputs(int x)
    {
        return (int)((N)(long)x) +
               (int)((N)(ulong)x) * 7;
    }

    public static int ByteOutputs(int x)
    {
        N a = (N)((x % 2999) - 0.75f);
        return (int)(byte)a +
               (int)(sbyte)a * 7 +
               (int)(char)a * 31;
    }

    public static int CheckedByteOutputs(int x)
    {
        N a = (N)(5.75f + x % 6);
        return (int)checked((byte)a) +
               (int)checked((sbyte)a) * 7 +
               (int)checked((char)a) * 31;
    }

    public static int ShortOutputs(int x)
    {
        N a = (N)((x % 2999) - 0.75f);
        return (int)(short)a +
               (int)(ushort)a * 7;
    }

    public static int CheckedShortOutputs(int x)
    {
        N a = (N)(5.75f + x % 6);
        return (int)checked((short)a) +
               (int)checked((ushort)a) * 7;
    }

    public static int IntOutputs(int x)
    {
        N a = (N)((x % 2999) - 0.75f);
        return (int)a +
               (int)(uint)a * 7 +
               (int)(nint)a * 31 +
               (int)(nuint)a * 131;
    }

    public static int CheckedIntOutputs(int x)
    {
        N a = (N)(5.75f + x % 6);
        return (int)checked((int)a) +
               (int)checked((uint)a) * 7 +
               (int)checked((nint)a) * 31 +
               (int)checked((nuint)a) * 131;
    }

    public static int LongOutputs(int x)
    {
        N a = (N)((x % 2999) - 0.75f);
        return (int)(long)a +
               (int)(ulong)a * 7;
    }

    public static int CheckedLongOutputs(int x)
    {
        N a = (N)(5.75f + x % 6);
        return (int)checked((long)a) +
               (int)checked((ulong)a) * 7;
    }

    public static int CheckedFailures(int x)
    {
        N a = x == 0 ? N.NaN : x == -1 ? N.NegativeInfinity : x == 1 ? N.PositiveInfinity :
              x < 0 ? (N)(-1.5f) : N.MaxValue;
        int flags = 0;
        try { flags += checked((byte)a); }
        catch (OverflowException) { flags |= 1; }
        try { flags += checked((short)a); }
        catch (OverflowException) { flags |= 2; }
        try { flags += checked((int)a); }
        catch (OverflowException) { flags |= 4; }
        try { flags += (int)checked((ulong)a); }
        catch (OverflowException) { flags |= 8; }
        return flags;
    }
}
