using System;
using System.Numerics;

public static class NamedMath32Cases
{
    private static int Score(double x) => double.IsNaN(x) ? 917 : double.IsInfinity(x) ? 509 : (int)(x * 10000);

    private static T Trig<T>(T x) where T : IFloatingPointIeee754<T> =>
        T.Sin(x) + T.Cos(x) + T.Tan(x) + T.Acos(x) + T.Asin(x) + T.Atan(x) +
        T.Atan2(x, T.One) + T.DegreesToRadians(x) + T.RadiansToDegrees(x);

    public static int GenericTrig(int x)
    {
        double d = x % 9 / 16d;
        return Score(Trig(d)) + Score(Trig((float)d)) * 17;
    }

    private static T PiTrig<T>(T x) where T : IFloatingPointIeee754<T> =>
        T.SinPi(x) + T.CosPi(x) + T.TanPi(x) + T.AcosPi(x) + T.AsinPi(x) + T.AtanPi(x) +
        T.Atan2Pi(x, T.One);

    public static int GenericPiTrig(int x)
    {
        double d = x % 7 / 16d;
        return Score(PiTrig(d)) + Score(PiTrig((float)d)) * 13;
    }

    private static T Pair<T>(T x) where T : ITrigonometricFunctions<T>
    {
        var a = T.SinCos(x);
        var b = T.SinCosPi(x);
        return a.Sin + a.Cos + b.SinPi - b.CosPi;
    }

    public static int GenericPair(int x)
    {
        double d = x % 7 / 16d;
        return Score(Pair(d)) + Score(Pair((float)d)) * 31;
    }

    private static T Exponential<T>(T x) where T : IFloatingPointIeee754<T> =>
        T.Exp(x) + T.Exp2(x) + T.Exp10(x) + T.ExpM1(x) + T.Exp2M1(x) + T.Exp10M1(x);

    public static int GenericExponential(int x)
    {
        double d = x % 7 / 16d;
        return Score(Exponential(d)) + Score(Exponential((float)d)) * 11;
    }

    private static T Logs<T>(T x, T y) where T : IFloatingPointIeee754<T> =>
        T.Log(x) + T.Log(x, y) + T.Log10(x) + T.Log2(x) + T.LogP1(x) + T.Log10P1(x) + T.Log2P1(x);

    public static int GenericLogs(int x)
    {
        double d = 1 + x % 7 / 16d;
        return Score(Logs(d, 3d)) + Score(Logs((float)d, 3f)) * 5;
    }

    private static T Hyperbolic<T>(T x) where T : IFloatingPointIeee754<T> =>
        T.Sinh(x) + T.Cosh(x) + T.Tanh(x) + T.Asinh(x) + T.Acosh(T.One + T.Abs(x)) + T.Atanh(x);

    public static int GenericHyperbolic(int x)
    {
        double d = x % 7 / 16d;
        return Score(Hyperbolic(d)) + Score(Hyperbolic((float)d)) * 23;
    }

    private static T Roots<T>(T x, T y) where T : IFloatingPointIeee754<T> =>
        T.Sqrt(x) + T.Cbrt(x) + T.Hypot(x, y) + T.RootN(x, 5) + T.Pow(x, y);

    public static int GenericRoots(int x)
    {
        double d = 1 + x % 7 / 16d;
        return Score(Roots(d, 2d)) + Score(Roots((float)d, 2f)) * 5;
    }

    private static T Operations<T>(T x, T y, T z) where T : IFloatingPointIeee754<T> =>
        T.ScaleB(x, -2) + T.FusedMultiplyAdd(x, y, z) + T.Ieee754Remainder(x, y) +
        T.Lerp(x, y, z) +
        T.BitDecrement(x) + T.BitIncrement(x);

    private static int Exponent<T>(T value) where T : IFloatingPointIeee754<T> => T.ILogB(value);

    public static int GenericOperations(int x)
    {
        double d = x % 7 / 16d;
        return Score(Operations(d, 4d, -1d)) + 11 * Score(Operations((float)d, 4f, -1f)) +
            Exponent(d) * 41 + Exponent((float)d) * 23;
    }

    // IEEE reciprocal estimates can use a processor approximation or the
    // correctly rounded operation. Check both residuals separately, before
    // mixing them with any other arithmetic. 2^-11 covers SSE's estimate.
    private static int Estimate<T>(T value, T bound) where T : IFloatingPointIeee754<T>
    {
        T r = T.ReciprocalEstimate(value);
        T s = T.ReciprocalSqrtEstimate(value);
        int score = T.Abs(value * r - T.One) < bound ? 1 : 0;
        score += T.Abs(T.Sqrt(value) * s - T.One) < bound ? 2 : 0;
        score += T.IsPositiveInfinity(T.ReciprocalEstimate(T.Zero)) ? 4 : 0;
        score += T.IsNegativeInfinity(T.ReciprocalEstimate(T.NegativeZero)) ? 8 : 0;
        score += T.IsPositiveInfinity(T.ReciprocalSqrtEstimate(T.Zero)) ? 16 : 0;
        score += T.IsNegativeInfinity(T.ReciprocalSqrtEstimate(T.NegativeZero)) ? 32 : 0;
        score += T.IsNaN(T.ReciprocalSqrtEstimate(T.NegativeOne)) ? 64 : 0;
        score += T.IsZero(T.ReciprocalEstimate(T.PositiveInfinity)) ? 128 : 0;
        score += T.IsZero(T.ReciprocalSqrtEstimate(T.PositiveInfinity)) ? 256 : 0;
        return score;
    }

    public static int GenericEstimates(int x)
    {
        int value = (x & 15) + 1;
        int a = Estimate(4f, 1f / 2048);
        int b = Estimate((float)value, 1f / 2048);
        int c = Estimate(4d, 1e-14);
        int d = Estimate((double)value, 1e-14);
        return (a & b) | ((c & d) << 9);
    }

    private static T Rounding<T>(T value) where T : IFloatingPoint<T> =>
        T.Ceiling(value) + T.Floor(value) + T.Truncate(value) + T.Round(value) + T.Round(value, 2) +
        T.Round(value, MidpointRounding.AwayFromZero) + T.Round(value, 1, MidpointRounding.ToNegativeInfinity);

    public static int GenericRounding(int x)
    {
        double d = x % 7 / 2d;
        return Score(Rounding(d)) + Score(Rounding((float)d)) * 5;
    }

    private static T Constants<T>(T x) where T : IFloatingPointConstants<T> => x * T.E - T.Pi + T.Tau;
    private static int Special<T>(T x) where T : IFloatingPointIeee754<T>, IMinMaxValue<T> =>
        (T.IsNaN(T.NaN) ? 1 : 0) + (T.IsNegative(T.NegativeZero) ? 2 : 0) +
        (T.IsPositiveInfinity(T.PositiveInfinity) ? 4 : 0) +
        (T.IsNegativeInfinity(T.NegativeInfinity) ? 8 : 0) +
        (T.IsSubnormal(T.Epsilon) ? 16 : 0) + (T.IsZero(x) ? 32 : 0) +
        (x < T.MaxValue && x > T.MinValue ? 64 : 0) + (T.IsNormal(x) ? 128 : 0);

    public static int GenericConstants(int x)
    {
        double d = x % 7 / 16d;
        return Score(Constants(d)) + Score(Constants((float)d)) + 11 * Special(d) + 43 * Special((float)d);
    }

    private static int Convert<T>(T x) where T : IFloatingPoint<T> =>
        T.ConvertToInteger<int>(x) + 11 * T.ConvertToIntegerNative<int>(x);

    private static T From<T>(int x) where T : IFloatingPoint<T> =>
        T.CreateChecked(x) + T.CreateSaturating(x) + T.CreateTruncating(x);

    public static int GenericConvert(int x)
    {
        double d = x * 3.25;
        int n = x % 11;
        return Convert(d) + 3 * Convert((float)d) + (int)From<float>(n) + (int)From<double>(n);
    }

    private static int Width<T>(T value) where T : IFloatingPoint<T> =>
        value.GetExponentByteCount() + 7 * value.GetExponentShortestBitLength() +
        139 * value.GetSignificandByteCount() + 113 * value.GetSignificandBitLength();

    public static int GenericWidth(int x)
    {
        double value = x == 0 ? double.PositiveInfinity : x == 1 ? double.NaN : x < 0 ? x / 123.0 : 0;
        return Width(value) * 31 + Width((float)value);
    }

    private static int Digest(byte[] data)
    {
        int v = data.Length;
        for (int i = 0; i < data.Length; ++i) v = unchecked(v * 31 + data[i]);
        return v;
    }

    private static int ExponentBytes<T>(T number, int n) where T : IFloatingPoint<T>
    {
        byte[] data = new byte[8];
        Span<byte> output = data.AsSpan(4, 2);
        int count = number.WriteExponentBigEndian(data) + number.WriteExponentLittleEndian(data, 2) +
            number.WriteExponentBigEndian(output);
        int value = Digest(data);
        count += number.WriteExponentLittleEndian(data) + number.WriteExponentBigEndian(data, 2) +
            number.WriteExponentLittleEndian(output);
        value += Digest(data) * 5;
        Span<byte> probe = data.AsSpan(0, n);
        bool a = number.TryWriteExponentBigEndian(probe, out int first);
        bool b = number.TryWriteExponentLittleEndian(probe, out int second);
        return value + count * 17 + first * 11 + second * 13 + (a ? 19 : 0) + (b ? 23 : 0) + Digest(data);
    }

    public static int GenericExponentBytes(int x)
    {
        double d = x == 1 ? double.NaN : x == 0 ? 0 : x / 123.0;
        int n = x < 0 ? 1 : x == 0 ? 0 : 2;
        return ExponentBytes(d, n) * 37 + ExponentBytes((float)d, n);
    }

    private static int SignificandBytes<T>(T number, int n) where T : IFloatingPoint<T>
    {
        byte[] data = new byte[24];
        Span<byte> output = data.AsSpan(16, 8);
        int count = number.WriteSignificandBigEndian(data) + number.WriteSignificandLittleEndian(data, 8) +
            number.WriteSignificandBigEndian(output);
        int value = Digest(data);
        count += number.WriteSignificandLittleEndian(data) + number.WriteSignificandBigEndian(data, 8) +
            number.WriteSignificandLittleEndian(output);
        value += Digest(data) * 3;
        Span<byte> probe = data.AsSpan(0, n);
        bool a = number.TryWriteSignificandBigEndian(probe, out int first);
        bool b = number.TryWriteSignificandLittleEndian(probe, out int second);
        return value + count * 17 + first * 11 + second * 13 + (a ? 19 : 0) + (b ? 23 : 0) + Digest(data);
    }

    public static int GenericSignificandBytes(int x)
    {
        double d = x == 1 ? double.NaN : x == 0 ? 0 : x / 123.0;
        int n = x < 0 ? 4 : x == 0 ? 1 : 8;
        return SignificandBytes(d, n) * 31 + SignificandBytes((float)d, n);
    }

    private static T Scale<T>(T value, T bias) where T : INumber<T>, ISignedNumber<T>
    {
        T x = value * T.MultiplicativeIdentity + T.AdditiveIdentity;
        T limited = T.ClampNative(T.Min(x, bias), T.NegativeOne, T.One);
        T max = T.MaxMagnitude(T.MinNumber(x, bias), T.MaxNumber(x, T.NegativeOne));
        return x / bias + x % bias + T.MaxMagnitudeNumber(limited, x) * T.MinMagnitudeNumber(x, bias)
            - T.MinMagnitude(max, bias) + T.CopySign(T.One, x) * max;
    }

    public static int GenericScale(int x)
    {
        double value = x % 19 / 8d;
        return Score(Scale(value, 2d)) + 17 * Score(Scale((float)value, 2f));
    }

    private static int Classification<T>(T x) where T : IBinaryNumber<T> =>
        (T.IsFinite(x) ? 1 : 0) + (T.IsEvenInteger(x) ? 2 : 0) + (T.IsInteger(x) ? 4 : 0) +
        (T.IsOddInteger(x) ? 8 : 0) + (T.IsPositive(x) ? 16 : 0) + (T.IsPow2(x) ? 32 : 0) +
        (T.IsInfinity(x) ? 64 : 0) + (T.IsRealNumber(x) ? 128 : 0) +
        (T.IsCanonical(x) ? 256 : 0) + (T.IsComplexNumber(x) ? 512 : 0) + (T.IsImaginaryNumber(x) ? 1024 : 0) +
        (x == T.Zero ? 2048 : 0) + (x != T.One ? 4096 : 0) + (x >= T.One ? 8192 : 0) +
        (x <= T.Zero ? 16384 : 0) + T.Radix;

    public static int GenericClassification(int x)
    {
        double value = x == 1 ? double.NaN : x == 0 ? -0d : x == -1 ? double.NegativeInfinity : x % 19;
        return Classification(value) + 19 * Classification((float)value);
    }

    private static T Bitwise<T>(T x) where T : IBinaryNumber<T> =>
        ((~x ^ T.AllBitsSet) | x) & T.AllBitsSet;

    public static int GenericBits(int x) => Score(Bitwise(x % 17 / 8d)) + 5 * Score(Bitwise(x % 17 / 4f));
}
