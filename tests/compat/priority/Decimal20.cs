using System;

public static class Decimal20Cases
{
    private static int Bits(decimal value)
    {
        int[] w = decimal.GetBits(value);
        return ((w[0] * 31 + w[1]) * 31 + w[2]) * 31 + w[3];
    }

    public static int DecimalBounds(int x)
    {
        decimal d = new decimal(x, 0, 0, x < 0, 2);
        int h = Bits(Math.Abs(d));
        h = h * 31 + Bits(Math.Clamp(d, -1.25m, 1.25m));
        h = h * 31 + Bits(Math.Min(d, 0.010m));
        h = h * 31 + Bits(Math.Max(d, -0.010m));
        return h * 31 + Math.Sign(d);
    }

    public static int DecimalRounding(int x)
    {
        decimal d = new decimal((x & 7) * 100 + 50, 0, 0, x < 0, 2);
        int h = Bits(Math.Round(d));
        h = h * 31 + Bits(Math.Round(d, 1));
        h = h * 31 + Bits(Math.Round(d, MidpointRounding.AwayFromZero));
        h = h * 31 + Bits(Math.Round(d, 1, MidpointRounding.ToPositiveInfinity));
        h = h * 31 + Bits(Math.Floor(d));
        h = h * 31 + Bits(Math.Ceiling(d));
        return h * 31 + Bits(Math.Truncate(d));
    }

    public static int WidenedProduct(int x)
    {
        long a = Math.BigMul(x, x - 1);
        ulong b = Math.BigMul((uint)x, (uint)~x);
        return (int)(a >> 32) * 31 + (int)(b >> 32);
    }

    public static int IntegralSbyte(int x)
    {
        int h = (int)Math.Min((sbyte)(x % 127), (sbyte)(-42));
        h = h * 31 + (int)Math.Max((sbyte)(x % 127), (sbyte)(-42));
        h = h * 31 + (int)Math.Clamp((sbyte)(x % 127), (sbyte)(-42), (sbyte)67);
        h = h * 31 + (int)Math.Abs((sbyte)(x % 127));
        h = h * 31 + Math.Sign((sbyte)(x % 127));
        return h;
    }

    public static int IntegralShort(int x)
    {
        short a = (short)(x % 32767);
        short b = (short)(-42);
        int h = (int)Math.Min(a, b);
        h = h * 31 + (int)Math.Max(a, b);
        h = h * 31 + (int)Math.Clamp(a, b, (short)67);
        h = h * 31 + (int)Math.Abs(a);
        h = h * 31 + Math.Sign(a);
        return h;
    }

    public static int IntegralLong(int x)
    {
        long a = (long)((long)x * 123456789);
        long b = (long)(-42);
        int h = (int)Math.Min(a, b);
        h = h * 31 + (int)Math.Max(a, b);
        h = h * 31 + (int)Math.Clamp(a, b, (long)67);
        h = h * 31 + (int)Math.Abs(a);
        h = h * 31 + Math.Sign(a);
        return h;
    }

    public static int IntegralNint(int x)
    {
        nint a = (nint)(x % 1717);
        nint b = (nint)(-42);
        int h = (int)Math.Min(a, b);
        h = h * 31 + (int)Math.Max(a, b);
        h = h * 31 + (int)Math.Clamp(a, b, (nint)67);
        h = h * 31 + (int)Math.Abs(a);
        h = h * 31 + Math.Sign(a);
        return h;
    }

    public static int IntegralByte(int x)
    {
        int h = (int)Math.Min((byte)x, (byte)42);
        h = h * 31 + (int)Math.Max((byte)x, (byte)42);
        h = h * 31 + (int)Math.Clamp((byte)x, (byte)42, (byte)67);
        return h;
    }

    public static int IntegralUshort(int x)
    {
        ushort a = (ushort)(x);
        ushort b = (ushort)(+42);
        int h = (int)Math.Min(a, b);
        h = h * 31 + (int)Math.Max(a, b);
        h = h * 31 + (int)Math.Clamp(a, b, (ushort)67);
        return h;
    }

    public static int IntegralUint(int x)
    {
        uint a = (uint)(x);
        uint b = (uint)(+42);
        int h = (int)Math.Min(a, b);
        h = h * 31 + (int)Math.Max(a, b);
        h = h * 31 + (int)Math.Clamp(a, b, (uint)67);
        return h;
    }

    public static int IntegralUlong(int x)
    {
        ulong a = (ulong)((ulong)(uint)x * 123456789UL);
        ulong b = (ulong)(+42);
        int h = (int)Math.Min(a, b);
        h = h * 31 + (int)Math.Max(a, b);
        h = h * 31 + (int)Math.Clamp(a, b, (ulong)67);
        return h;
    }

    public static int IntegralNuint(int x)
    {
        nuint a = (nuint)((uint)x);
        nuint b = (nuint)(+42);
        int h = (int)Math.Min(a, b);
        h = h * 31 + (int)Math.Max(a, b);
        h = h * 31 + (int)Math.Clamp(a, b, (nuint)67);
        return h;
    }

    public static int DoubleTrig(int x)
    {
        double a = (x & 7) * 0.03125 + 0.125;
        int h = x;
        h = h * 31 + (int)(Math.Sin(a) * 1000);
        h = h * 31 + (int)(Math.Cos(a) * 1000);
        h = h * 31 + (int)(Math.Tan(a) * 1000);
        h = h * 31 + (int)(Math.Asin(a) * 1000);
        h = h * 31 + (int)(Math.Acos(a) * 1000);
        h = h * 31 + (int)(Math.Atan(a) * 1000);
        h = h * 31 + (int)(Math.Atan2(a, -1.5) * 1000);
        h = h * 31 + (int)(Math.Sinh(a) * 1000);
        h = h * 31 + (int)(Math.Cosh(a) * 1000);
        h = h * 31 + (int)(Math.Tanh(a) * 1000);
        h = h * 31 + (int)(Math.Asinh(a) * 1000);
        h = h * 31 + (int)(Math.Acosh(a + 1.125) * 1000);
        h = h * 31 + (int)(Math.Atanh(a) * 1000);
        return h;
    }

    public static int DoubleRoots(int x)
    {
        double a = (x & 7) * 0.03125 + 0.125;
        int h = x;
        h = h * 31 + (int)(Math.Cbrt(-a) * 1000);
        h = h * 31 + (int)(Math.Exp(a) * 1000);
        h = h * 31 + (int)(Math.Log(a) * 1000);
        h = h * 31 + (int)(Math.Log(a, 3.5) * 1000);
        h = h * 31 + (int)(Math.Log10(a) * 1000);
        h = h * 31 + (int)(Math.Log2(a) * 1000);
        h = h * 31 + (int)(Math.Pow(a, 1.25) * 1000);
        h = h * 31 + (int)(Math.Sqrt(a) * 1000);
        h = h * 31 + (int)(Math.FusedMultiplyAdd(a, -1.25, 0.5) * 1000);
        h = h * 31 + (int)(Math.IEEERemainder(1.125, a) * 1000);
        h = h * 31 + (int)(Math.ScaleB(a, (x & 7) - 4) * 1000);
        h = h * 31 + (int)(Math.ILogB(a) * 1000);
        return h;
    }

    public static int DoubleMagnitude(int x)
    {
        double a = (x & 7) * 0.03125 + 0.125;
        int h = x;
        h = h * 31 + (int)(Math.Abs(-a) * 1000);
        h = h * 31 + (int)(Math.CopySign(a, -0.0) * 1000);
        h = h * 31 + (int)(Math.Min(a, -a) * 1000);
        h = h * 31 + (int)(Math.Max(-a, a) * 1000);
        h = h * 31 + (int)(Math.MinMagnitude(a, -a) * 1000);
        h = h * 31 + (int)(Math.MaxMagnitude(-a, a) * 1000);
        h = h * 31 + (int)(Math.MinMagnitude(a, -0.25) * 1000);
        h = h * 31 + (int)(Math.MaxMagnitude(a, -0.25) * 1000);
        h = h * 31 + (int)(Math.Sign(-a) * 1000);
        return h;
    }

    public static int DoubleRound(int x)
    {
        double a = ((x & 7) - 2) * 0.125 - 0.5;
        int h = (int)Math.Round(a);
        h = h * 31 + (int)(Math.Round(a, 2) * 100);
        h = h * 31 + (int)Math.Round(a, MidpointRounding.AwayFromZero);
        h = h * 31 + (int)(Math.Round(a, 1, MidpointRounding.ToNegativeInfinity) * 10);
        h = h * 31 + (int)Math.Floor(a);
        h = h * 31 + (int)Math.Ceiling(a);
        return h * 31 + (int)Math.Truncate(a);
    }

    public static int DoubleNext(int x)
    {
        double a = x;
        int h = Math.BitIncrement(a) > a ? 7 : 11;
        if (Math.BitDecrement(a) < a) h += 13;
        if (Math.BitDecrement(0.0) < 0.0) h += 17;
        if (Math.BitIncrement(-0.0) > 0.0) h += 19;
        return h + (int)Math.CopySign(23.0, Math.Min(-0.0, 0.0));
    }

    public static int SingleTrig(int x)
    {
        float a = (x & 7) * 0.03125f + 0.125f;
        int h = x;
        h = h * 31 + (int)(MathF.Sin(a) * 1000);
        h = h * 31 + (int)(MathF.Cos(a) * 1000);
        h = h * 31 + (int)(MathF.Tan(a) * 1000);
        h = h * 31 + (int)(MathF.Asin(a) * 1000);
        h = h * 31 + (int)(MathF.Acos(a) * 1000);
        h = h * 31 + (int)(MathF.Atan(a) * 1000);
        h = h * 31 + (int)(MathF.Atan2(a, -1.5f) * 1000);
        h = h * 31 + (int)(MathF.Sinh(a) * 1000);
        h = h * 31 + (int)(MathF.Cosh(a) * 1000);
        h = h * 31 + (int)(MathF.Tanh(a) * 1000);
        h = h * 31 + (int)(MathF.Asinh(a) * 1000);
        h = h * 31 + (int)(MathF.Acosh(a + 1.125f) * 1000);
        h = h * 31 + (int)(MathF.Atanh(a) * 1000);
        return h;
    }

    public static int SingleRoots(int x)
    {
        float a = (x & 7) * 0.03125f + 0.125f;
        int h = x;
        h = h * 31 + (int)(MathF.Cbrt(-a) * 1000);
        h = h * 31 + (int)(MathF.Exp(a) * 1000);
        h = h * 31 + (int)(MathF.Log(a) * 1000);
        h = h * 31 + (int)(MathF.Log(a, 3.5f) * 1000);
        h = h * 31 + (int)(MathF.Log10(a) * 1000);
        h = h * 31 + (int)(MathF.Log2(a) * 1000);
        h = h * 31 + (int)(MathF.Pow(a, 1.25f) * 1000);
        h = h * 31 + (int)(MathF.Sqrt(a) * 1000);
        h = h * 31 + (int)(MathF.FusedMultiplyAdd(a, -1.25f, 0.5f) * 1000);
        h = h * 31 + (int)(MathF.IEEERemainder(1.125f, a) * 1000);
        h = h * 31 + (int)(MathF.ScaleB(a, (x & 7) - 4) * 1000);
        h = h * 31 + (int)(MathF.ILogB(a) * 1000);
        return h;
    }

    public static int SingleMagnitude(int x)
    {
        float a = (x & 7) * 0.03125f + 0.125f;
        int h = x;
        h = h * 31 + (int)(MathF.Abs(-a) * 1000);
        h = h * 31 + (int)(MathF.CopySign(a, -0.0f) * 1000);
        h = h * 31 + (int)(MathF.Min(a, -a) * 1000);
        h = h * 31 + (int)(MathF.Max(-a, a) * 1000);
        h = h * 31 + (int)(MathF.MinMagnitude(a, -a) * 1000);
        h = h * 31 + (int)(MathF.MaxMagnitude(-a, a) * 1000);
        h = h * 31 + (int)(MathF.MinMagnitude(a, -0.25f) * 1000);
        h = h * 31 + (int)(MathF.MaxMagnitude(a, -0.25f) * 1000);
        h = h * 31 + (int)(MathF.Sign(-a) * 1000);
        return h;
    }

    public static int SingleRound(int x)
    {
        float a = ((x & 7) - 2) * 0.125f - 0.5f;
        int h = (int)MathF.Round(a);
        h = h * 31 + (int)(MathF.Round(a, 2) * 100);
        h = h * 31 + (int)MathF.Round(a, MidpointRounding.AwayFromZero);
        h = h * 31 + (int)(MathF.Round(a, 1, MidpointRounding.ToNegativeInfinity) * 10);
        h = h * 31 + (int)MathF.Floor(a);
        h = h * 31 + (int)MathF.Ceiling(a);
        return h * 31 + (int)MathF.Truncate(a);
    }

    public static int SingleNext(int x)
    {
        float a = x;
        int h = MathF.BitIncrement(a) > a ? 7 : 11;
        if (MathF.BitDecrement(a) < a) h += 13;
        if (MathF.BitDecrement(0.0f) < 0.0f) h += 17;
        if (MathF.BitIncrement(-0.0f) > 0.0f) h += 19;
        return h + (int)MathF.CopySign(23.0f, MathF.Min(-0.0f, 0.0f));
    }

    public static int FloatingBounds(int x)
    {
        float f = x;
        int h = (int)Math.Abs(f) ^ Math.Sign(f);
        h = h * 31 + (int)Math.Min(f, 17.0f);
        h = h * 31 + (int)Math.Max(f, -19.0f);
        h = h * 31 + (int)Math.Clamp(f, -3.0f, 5.0f);
        return h * 31 + (int)Math.Clamp((double)x, -7.0, 11.0);
    }

    public static int Failures(int x)
    {
        int h = 0;
        try { h = (int)Math.Abs(x < 0 ? long.MinValue : x); }
        catch (OverflowException) { h = 41; }
        try { h += Math.Sign(x < 0 ? double.NaN : x); }
        catch (ArithmeticException) { h += 43; }
        try { h += (int)Math.Round(1.25, x < 0 ? -1 : 1); }
        catch (ArgumentOutOfRangeException) { h += 47; }
        try { h += (int)MathF.Round(-1.25f, (MidpointRounding)(x < 0 ? 7 : 3)); }
        catch (ArgumentException) { h += 53; }
        try { h += (int)Math.Clamp((long)x, 3L, x < 0 ? 1L : 9L); }
        catch (ArgumentException) { h += 59; }
        return h;
    }

    public static int LargeRounding(int x)
    {
        const MidpointRounding invalid = (MidpointRounding)8;
        double a = x < 0 ? double.NaN : x == 0 ? double.PositiveInfinity : 1e16;
        float b = x < 0 ? float.NaN : x == 0 ? float.PositiveInfinity : 1e8f;
        int h = Math.ILogB(Math.Round(a, 0, invalid));
        h = h * 31 + MathF.ILogB(MathF.Round(b, 0, invalid));
        try { h += Math.ILogB(Math.Round(a, invalid)); }
        catch (ArgumentException) { h += 61; }
        try { h += MathF.ILogB(MathF.Round(b, invalid)); }
        catch (ArgumentException) { h += 67; }
        return h;
    }
}
