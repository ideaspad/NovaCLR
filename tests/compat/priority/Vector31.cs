using System;
using System.Runtime.Intrinsics;

public static class Vector31Cases
{
    public static int SingleMath64(int x)
    {
        var a = Vector64.Create(((x % 17) + 2.5f) * 0.25f);
        var b = Vector64.Create(2.5f);
        var c = Vector64.Create(0.25f);
        int hash = 0;
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Round(b, MidpointRounding.AwayFromZero)) * 1000f);
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Cos(a)) * 1000f);
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Sin(a)) * 1000f);
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Exp(a)) * 1000f);
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Log(Vector64.Abs(a))) * 1000f);
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Log2(Vector64.Abs(a))) * 1000f);
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.DegreesToRadians(a)) * 1000f);
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.RadiansToDegrees(a)) * 1000f);
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Hypot(a, b)) * 1000f);
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.FusedMultiplyAdd(a, b, c)) * 1000f);
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Lerp(a, b, c)) * 1000f);
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.MultiplyAddEstimate(a, b, c)) * 1000f);
        return hash;
    }

    public static int SingleConvert64(int x)
    {
        var a = Vector64.Create((float)x * 0.25f);
        var b = Vector64.Create((float)(x & 65535) + 0.75f);
        int hash = 0;
        hash = hash * 31 + (int)Vector64.ToScalar(Vector64.ConvertToInt32(a));
        hash = hash * 31 + (int)Vector64.ToScalar(Vector64.ConvertToInt32Native(a));
        hash = hash * 31 + (int)Vector64.ToScalar(Vector64.ConvertToInt32(Vector64.Create(float.NaN)));
        hash = hash * 31 + (int)Vector64.ToScalar(Vector64.ConvertToInt32(Vector64.Create(float.PositiveInfinity)));
        hash = hash * 31 + (int)Vector64.ToScalar(Vector64.ConvertToInt32(Vector64.Create(float.NegativeInfinity)));
        hash = hash * 31 + (int)Vector64.ToScalar(Vector64.ConvertToUInt32(b));
        hash = hash * 31 + (int)Vector64.ToScalar(Vector64.ConvertToUInt32Native(b));
        hash = hash * 31 + (int)Vector64.ToScalar(Vector64.ConvertToUInt32(Vector64.Create(float.NaN)));
        hash = hash * 31 + (int)Vector64.ToScalar(Vector64.ConvertToUInt32(Vector64.Create(float.PositiveInfinity)));
        hash = hash * 31 + (int)Vector64.ToScalar(Vector64.ConvertToUInt32(Vector64.Create(float.NegativeInfinity)));
        hash = hash * 31 + (int)Vector64.ToScalar(Vector64.ConvertToSingle(Vector64.Create((int)(x % 17))));
        hash = hash * 31 + (int)Vector64.ToScalar(Vector64.ConvertToSingle(Vector64.Create((uint)(x % 17))));
        return hash;
    }

    public static int DoubleMath64(int x)
    {
        var a = Vector64.Create(((x % 17) + 2.5d) * 0.25d);
        var b = Vector64.Create(2.5d);
        var c = Vector64.Create(0.25d);
        int hash = 0;
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Round(b, MidpointRounding.AwayFromZero)) * 1000d);
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Cos(a)) * 1000d);
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Sin(a)) * 1000d);
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Exp(a)) * 1000d);
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Log(Vector64.Abs(a))) * 1000d);
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Log2(Vector64.Abs(a))) * 1000d);
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.DegreesToRadians(a)) * 1000d);
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.RadiansToDegrees(a)) * 1000d);
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Hypot(a, b)) * 1000d);
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.FusedMultiplyAdd(a, b, c)) * 1000d);
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.Lerp(a, b, c)) * 1000d);
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.MultiplyAddEstimate(a, b, c)) * 1000d);
        return hash;
    }

    public static int DoubleConvert64(int x)
    {
        var a = Vector64.Create((double)x * 0.25d);
        var b = Vector64.Create((double)(x & 65535) + 0.75d);
        int hash = 0;
        hash = hash * 31 + (int)Vector64.ToScalar(Vector64.ConvertToInt64(a));
        hash = hash * 31 + (int)Vector64.ToScalar(Vector64.ConvertToInt64Native(a));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ConvertToInt64(Vector64.Create(double.NaN))) >> 32);
        hash = hash * 31 + (int)Vector64.ToScalar(Vector64.ConvertToInt64(Vector64.Create(double.NaN)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ConvertToInt64(Vector64.Create(double.PositiveInfinity))) >> 32);
        hash = hash * 31 + (int)Vector64.ToScalar(Vector64.ConvertToInt64(Vector64.Create(double.PositiveInfinity)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ConvertToInt64(Vector64.Create(double.NegativeInfinity))) >> 32);
        hash = hash * 31 + (int)Vector64.ToScalar(Vector64.ConvertToInt64(Vector64.Create(double.NegativeInfinity)));
        hash = hash * 31 + (int)Vector64.ToScalar(Vector64.ConvertToUInt64(b));
        hash = hash * 31 + (int)Vector64.ToScalar(Vector64.ConvertToUInt64Native(b));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ConvertToUInt64(Vector64.Create(double.NaN))) >> 32);
        hash = hash * 31 + (int)Vector64.ToScalar(Vector64.ConvertToUInt64(Vector64.Create(double.NaN)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ConvertToUInt64(Vector64.Create(double.PositiveInfinity))) >> 32);
        hash = hash * 31 + (int)Vector64.ToScalar(Vector64.ConvertToUInt64(Vector64.Create(double.PositiveInfinity)));
        hash = hash * 31 + (int)(Vector64.ToScalar(Vector64.ConvertToUInt64(Vector64.Create(double.NegativeInfinity))) >> 32);
        hash = hash * 31 + (int)Vector64.ToScalar(Vector64.ConvertToUInt64(Vector64.Create(double.NegativeInfinity)));
        hash = hash * 31 + (int)Vector64.ToScalar(Vector64.ConvertToDouble(Vector64.Create((long)(x % 17))));
        hash = hash * 31 + (int)Vector64.ToScalar(Vector64.ConvertToDouble(Vector64.Create((ulong)(x % 17))));
        return hash;
    }

    public static int SingleMath128(int x)
    {
        var a = Vector128.Create(((x % 17) + 2.5f) * 0.25f);
        var b = Vector128.Create(2.5f);
        var c = Vector128.Create(0.25f);
        int hash = 0;
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Round(b, MidpointRounding.AwayFromZero)) * 1000f);
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Cos(a)) * 1000f);
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Sin(a)) * 1000f);
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Exp(a)) * 1000f);
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Log(Vector128.Abs(a))) * 1000f);
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Log2(Vector128.Abs(a))) * 1000f);
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.DegreesToRadians(a)) * 1000f);
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.RadiansToDegrees(a)) * 1000f);
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Hypot(a, b)) * 1000f);
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.FusedMultiplyAdd(a, b, c)) * 1000f);
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Lerp(a, b, c)) * 1000f);
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.MultiplyAddEstimate(a, b, c)) * 1000f);
        return hash;
    }

    public static int SingleConvert128(int x)
    {
        var a = Vector128.Create((float)x * 0.25f);
        var b = Vector128.Create((float)(x & 65535) + 0.75f);
        int hash = 0;
        hash = hash * 31 + (int)Vector128.ToScalar(Vector128.ConvertToInt32(a));
        hash = hash * 31 + (int)Vector128.ToScalar(Vector128.ConvertToInt32Native(a));
        hash = hash * 31 + (int)Vector128.ToScalar(Vector128.ConvertToInt32(Vector128.Create(float.NaN)));
        hash = hash * 31 + (int)Vector128.ToScalar(Vector128.ConvertToInt32(Vector128.Create(float.PositiveInfinity)));
        hash = hash * 31 + (int)Vector128.ToScalar(Vector128.ConvertToInt32(Vector128.Create(float.NegativeInfinity)));
        hash = hash * 31 + (int)Vector128.ToScalar(Vector128.ConvertToUInt32(b));
        hash = hash * 31 + (int)Vector128.ToScalar(Vector128.ConvertToUInt32Native(b));
        hash = hash * 31 + (int)Vector128.ToScalar(Vector128.ConvertToUInt32(Vector128.Create(float.NaN)));
        hash = hash * 31 + (int)Vector128.ToScalar(Vector128.ConvertToUInt32(Vector128.Create(float.PositiveInfinity)));
        hash = hash * 31 + (int)Vector128.ToScalar(Vector128.ConvertToUInt32(Vector128.Create(float.NegativeInfinity)));
        hash = hash * 31 + (int)Vector128.ToScalar(Vector128.ConvertToSingle(Vector128.Create((int)(x % 17))));
        hash = hash * 31 + (int)Vector128.ToScalar(Vector128.ConvertToSingle(Vector128.Create((uint)(x % 17))));
        return hash;
    }

    public static int DoubleMath128(int x)
    {
        var a = Vector128.Create(((x % 17) + 2.5d) * 0.25d);
        var b = Vector128.Create(2.5d);
        var c = Vector128.Create(0.25d);
        int hash = 0;
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Round(b, MidpointRounding.AwayFromZero)) * 1000d);
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Cos(a)) * 1000d);
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Sin(a)) * 1000d);
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Exp(a)) * 1000d);
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Log(Vector128.Abs(a))) * 1000d);
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Log2(Vector128.Abs(a))) * 1000d);
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.DegreesToRadians(a)) * 1000d);
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.RadiansToDegrees(a)) * 1000d);
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Hypot(a, b)) * 1000d);
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.FusedMultiplyAdd(a, b, c)) * 1000d);
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.Lerp(a, b, c)) * 1000d);
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.MultiplyAddEstimate(a, b, c)) * 1000d);
        return hash;
    }

    public static int DoubleConvert128(int x)
    {
        var a = Vector128.Create((double)x * 0.25d);
        var b = Vector128.Create((double)(x & 65535) + 0.75d);
        int hash = 0;
        hash = hash * 31 + (int)Vector128.ToScalar(Vector128.ConvertToInt64(a));
        hash = hash * 31 + (int)Vector128.ToScalar(Vector128.ConvertToInt64Native(a));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ConvertToInt64(Vector128.Create(double.NaN))) >> 32);
        hash = hash * 31 + (int)Vector128.ToScalar(Vector128.ConvertToInt64(Vector128.Create(double.NaN)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ConvertToInt64(Vector128.Create(double.PositiveInfinity))) >> 32);
        hash = hash * 31 + (int)Vector128.ToScalar(Vector128.ConvertToInt64(Vector128.Create(double.PositiveInfinity)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ConvertToInt64(Vector128.Create(double.NegativeInfinity))) >> 32);
        hash = hash * 31 + (int)Vector128.ToScalar(Vector128.ConvertToInt64(Vector128.Create(double.NegativeInfinity)));
        hash = hash * 31 + (int)Vector128.ToScalar(Vector128.ConvertToUInt64(b));
        hash = hash * 31 + (int)Vector128.ToScalar(Vector128.ConvertToUInt64Native(b));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ConvertToUInt64(Vector128.Create(double.NaN))) >> 32);
        hash = hash * 31 + (int)Vector128.ToScalar(Vector128.ConvertToUInt64(Vector128.Create(double.NaN)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ConvertToUInt64(Vector128.Create(double.PositiveInfinity))) >> 32);
        hash = hash * 31 + (int)Vector128.ToScalar(Vector128.ConvertToUInt64(Vector128.Create(double.PositiveInfinity)));
        hash = hash * 31 + (int)(Vector128.ToScalar(Vector128.ConvertToUInt64(Vector128.Create(double.NegativeInfinity))) >> 32);
        hash = hash * 31 + (int)Vector128.ToScalar(Vector128.ConvertToUInt64(Vector128.Create(double.NegativeInfinity)));
        hash = hash * 31 + (int)Vector128.ToScalar(Vector128.ConvertToDouble(Vector128.Create((long)(x % 17))));
        hash = hash * 31 + (int)Vector128.ToScalar(Vector128.ConvertToDouble(Vector128.Create((ulong)(x % 17))));
        return hash;
    }

    public static int SingleMath256(int x)
    {
        var a = Vector256.Create(((x % 17) + 2.5f) * 0.25f);
        var b = Vector256.Create(2.5f);
        var c = Vector256.Create(0.25f);
        int hash = 0;
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Round(b, MidpointRounding.AwayFromZero)) * 1000f);
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Cos(a)) * 1000f);
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Sin(a)) * 1000f);
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Exp(a)) * 1000f);
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Log(Vector256.Abs(a))) * 1000f);
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Log2(Vector256.Abs(a))) * 1000f);
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.DegreesToRadians(a)) * 1000f);
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.RadiansToDegrees(a)) * 1000f);
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Hypot(a, b)) * 1000f);
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.FusedMultiplyAdd(a, b, c)) * 1000f);
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Lerp(a, b, c)) * 1000f);
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.MultiplyAddEstimate(a, b, c)) * 1000f);
        return hash;
    }

    public static int SingleConvert256(int x)
    {
        var a = Vector256.Create((float)x * 0.25f);
        var b = Vector256.Create((float)(x & 65535) + 0.75f);
        int hash = 0;
        hash = hash * 31 + (int)Vector256.ToScalar(Vector256.ConvertToInt32(a));
        hash = hash * 31 + (int)Vector256.ToScalar(Vector256.ConvertToInt32Native(a));
        hash = hash * 31 + (int)Vector256.ToScalar(Vector256.ConvertToInt32(Vector256.Create(float.NaN)));
        hash = hash * 31 + (int)Vector256.ToScalar(Vector256.ConvertToInt32(Vector256.Create(float.PositiveInfinity)));
        hash = hash * 31 + (int)Vector256.ToScalar(Vector256.ConvertToInt32(Vector256.Create(float.NegativeInfinity)));
        hash = hash * 31 + (int)Vector256.ToScalar(Vector256.ConvertToUInt32(b));
        hash = hash * 31 + (int)Vector256.ToScalar(Vector256.ConvertToUInt32Native(b));
        hash = hash * 31 + (int)Vector256.ToScalar(Vector256.ConvertToUInt32(Vector256.Create(float.NaN)));
        hash = hash * 31 + (int)Vector256.ToScalar(Vector256.ConvertToUInt32(Vector256.Create(float.PositiveInfinity)));
        hash = hash * 31 + (int)Vector256.ToScalar(Vector256.ConvertToUInt32(Vector256.Create(float.NegativeInfinity)));
        hash = hash * 31 + (int)Vector256.ToScalar(Vector256.ConvertToSingle(Vector256.Create((int)(x % 17))));
        hash = hash * 31 + (int)Vector256.ToScalar(Vector256.ConvertToSingle(Vector256.Create((uint)(x % 17))));
        return hash;
    }

    public static int DoubleMath256(int x)
    {
        var a = Vector256.Create(((x % 17) + 2.5d) * 0.25d);
        var b = Vector256.Create(2.5d);
        var c = Vector256.Create(0.25d);
        int hash = 0;
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Round(b, MidpointRounding.AwayFromZero)) * 1000d);
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Cos(a)) * 1000d);
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Sin(a)) * 1000d);
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Exp(a)) * 1000d);
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Log(Vector256.Abs(a))) * 1000d);
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Log2(Vector256.Abs(a))) * 1000d);
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.DegreesToRadians(a)) * 1000d);
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.RadiansToDegrees(a)) * 1000d);
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Hypot(a, b)) * 1000d);
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.FusedMultiplyAdd(a, b, c)) * 1000d);
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.Lerp(a, b, c)) * 1000d);
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.MultiplyAddEstimate(a, b, c)) * 1000d);
        return hash;
    }

    public static int DoubleConvert256(int x)
    {
        var a = Vector256.Create((double)x * 0.25d);
        var b = Vector256.Create((double)(x & 65535) + 0.75d);
        int hash = 0;
        hash = hash * 31 + (int)Vector256.ToScalar(Vector256.ConvertToInt64(a));
        hash = hash * 31 + (int)Vector256.ToScalar(Vector256.ConvertToInt64Native(a));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ConvertToInt64(Vector256.Create(double.NaN))) >> 32);
        hash = hash * 31 + (int)Vector256.ToScalar(Vector256.ConvertToInt64(Vector256.Create(double.NaN)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ConvertToInt64(Vector256.Create(double.PositiveInfinity))) >> 32);
        hash = hash * 31 + (int)Vector256.ToScalar(Vector256.ConvertToInt64(Vector256.Create(double.PositiveInfinity)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ConvertToInt64(Vector256.Create(double.NegativeInfinity))) >> 32);
        hash = hash * 31 + (int)Vector256.ToScalar(Vector256.ConvertToInt64(Vector256.Create(double.NegativeInfinity)));
        hash = hash * 31 + (int)Vector256.ToScalar(Vector256.ConvertToUInt64(b));
        hash = hash * 31 + (int)Vector256.ToScalar(Vector256.ConvertToUInt64Native(b));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ConvertToUInt64(Vector256.Create(double.NaN))) >> 32);
        hash = hash * 31 + (int)Vector256.ToScalar(Vector256.ConvertToUInt64(Vector256.Create(double.NaN)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ConvertToUInt64(Vector256.Create(double.PositiveInfinity))) >> 32);
        hash = hash * 31 + (int)Vector256.ToScalar(Vector256.ConvertToUInt64(Vector256.Create(double.PositiveInfinity)));
        hash = hash * 31 + (int)(Vector256.ToScalar(Vector256.ConvertToUInt64(Vector256.Create(double.NegativeInfinity))) >> 32);
        hash = hash * 31 + (int)Vector256.ToScalar(Vector256.ConvertToUInt64(Vector256.Create(double.NegativeInfinity)));
        hash = hash * 31 + (int)Vector256.ToScalar(Vector256.ConvertToDouble(Vector256.Create((long)(x % 17))));
        hash = hash * 31 + (int)Vector256.ToScalar(Vector256.ConvertToDouble(Vector256.Create((ulong)(x % 17))));
        return hash;
    }

    public static int SingleMath512(int x)
    {
        var a = Vector512.Create(((x % 17) + 2.5f) * 0.25f);
        var b = Vector512.Create(2.5f);
        var c = Vector512.Create(0.25f);
        int hash = 0;
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Round(b, MidpointRounding.AwayFromZero)) * 1000f);
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Cos(a)) * 1000f);
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Sin(a)) * 1000f);
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Exp(a)) * 1000f);
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Log(Vector512.Abs(a))) * 1000f);
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Log2(Vector512.Abs(a))) * 1000f);
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.DegreesToRadians(a)) * 1000f);
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.RadiansToDegrees(a)) * 1000f);
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Hypot(a, b)) * 1000f);
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.FusedMultiplyAdd(a, b, c)) * 1000f);
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Lerp(a, b, c)) * 1000f);
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.MultiplyAddEstimate(a, b, c)) * 1000f);
        return hash;
    }

    public static int SingleConvert512(int x)
    {
        var a = Vector512.Create((float)x * 0.25f);
        var b = Vector512.Create((float)(x & 65535) + 0.75f);
        int hash = 0;
        hash = hash * 31 + (int)Vector512.ToScalar(Vector512.ConvertToInt32(a));
        hash = hash * 31 + (int)Vector512.ToScalar(Vector512.ConvertToInt32Native(a));
        hash = hash * 31 + (int)Vector512.ToScalar(Vector512.ConvertToInt32(Vector512.Create(float.NaN)));
        hash = hash * 31 + (int)Vector512.ToScalar(Vector512.ConvertToInt32(Vector512.Create(float.PositiveInfinity)));
        hash = hash * 31 + (int)Vector512.ToScalar(Vector512.ConvertToInt32(Vector512.Create(float.NegativeInfinity)));
        hash = hash * 31 + (int)Vector512.ToScalar(Vector512.ConvertToUInt32(b));
        hash = hash * 31 + (int)Vector512.ToScalar(Vector512.ConvertToUInt32Native(b));
        hash = hash * 31 + (int)Vector512.ToScalar(Vector512.ConvertToUInt32(Vector512.Create(float.NaN)));
        hash = hash * 31 + (int)Vector512.ToScalar(Vector512.ConvertToUInt32(Vector512.Create(float.PositiveInfinity)));
        hash = hash * 31 + (int)Vector512.ToScalar(Vector512.ConvertToUInt32(Vector512.Create(float.NegativeInfinity)));
        hash = hash * 31 + (int)Vector512.ToScalar(Vector512.ConvertToSingle(Vector512.Create((int)(x % 17))));
        hash = hash * 31 + (int)Vector512.ToScalar(Vector512.ConvertToSingle(Vector512.Create((uint)(x % 17))));
        return hash;
    }

    public static int DoubleMath512(int x)
    {
        var a = Vector512.Create(((x % 17) + 2.5d) * 0.25d);
        var b = Vector512.Create(2.5d);
        var c = Vector512.Create(0.25d);
        int hash = 0;
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Round(b, MidpointRounding.AwayFromZero)) * 1000d);
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Cos(a)) * 1000d);
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Sin(a)) * 1000d);
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Exp(a)) * 1000d);
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Log(Vector512.Abs(a))) * 1000d);
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Log2(Vector512.Abs(a))) * 1000d);
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.DegreesToRadians(a)) * 1000d);
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.RadiansToDegrees(a)) * 1000d);
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Hypot(a, b)) * 1000d);
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.FusedMultiplyAdd(a, b, c)) * 1000d);
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.Lerp(a, b, c)) * 1000d);
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.MultiplyAddEstimate(a, b, c)) * 1000d);
        return hash;
    }

    public static int DoubleConvert512(int x)
    {
        var a = Vector512.Create((double)x * 0.25d);
        var b = Vector512.Create((double)(x & 65535) + 0.75d);
        int hash = 0;
        hash = hash * 31 + (int)Vector512.ToScalar(Vector512.ConvertToInt64(a));
        hash = hash * 31 + (int)Vector512.ToScalar(Vector512.ConvertToInt64Native(a));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ConvertToInt64(Vector512.Create(double.NaN))) >> 32);
        hash = hash * 31 + (int)Vector512.ToScalar(Vector512.ConvertToInt64(Vector512.Create(double.NaN)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ConvertToInt64(Vector512.Create(double.PositiveInfinity))) >> 32);
        hash = hash * 31 + (int)Vector512.ToScalar(Vector512.ConvertToInt64(Vector512.Create(double.PositiveInfinity)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ConvertToInt64(Vector512.Create(double.NegativeInfinity))) >> 32);
        hash = hash * 31 + (int)Vector512.ToScalar(Vector512.ConvertToInt64(Vector512.Create(double.NegativeInfinity)));
        hash = hash * 31 + (int)Vector512.ToScalar(Vector512.ConvertToUInt64(b));
        hash = hash * 31 + (int)Vector512.ToScalar(Vector512.ConvertToUInt64Native(b));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ConvertToUInt64(Vector512.Create(double.NaN))) >> 32);
        hash = hash * 31 + (int)Vector512.ToScalar(Vector512.ConvertToUInt64(Vector512.Create(double.NaN)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ConvertToUInt64(Vector512.Create(double.PositiveInfinity))) >> 32);
        hash = hash * 31 + (int)Vector512.ToScalar(Vector512.ConvertToUInt64(Vector512.Create(double.PositiveInfinity)));
        hash = hash * 31 + (int)(Vector512.ToScalar(Vector512.ConvertToUInt64(Vector512.Create(double.NegativeInfinity))) >> 32);
        hash = hash * 31 + (int)Vector512.ToScalar(Vector512.ConvertToUInt64(Vector512.Create(double.NegativeInfinity)));
        hash = hash * 31 + (int)Vector512.ToScalar(Vector512.ConvertToDouble(Vector512.Create((long)(x % 17))));
        hash = hash * 31 + (int)Vector512.ToScalar(Vector512.ConvertToDouble(Vector512.Create((ulong)(x % 17))));
        return hash;
    }
}
