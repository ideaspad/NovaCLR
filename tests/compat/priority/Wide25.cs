using System;

public static class Wide25Cases
{
    private static int Fold(double x)
    {
        long bits = BitConverter.DoubleToInt64Bits(x);
        return (int)bits ^ (int)(bits >> 32);
    }

    public static int SignedFloats(int x)
    {
        var a = ((Int128)x << 95) + 0x123456789ABCDEFL;
        var b = ((Int128)1 << 120) + ((Int128)1 << 96) + x;
        return Fold((double)a) + 3 * BitConverter.SingleToInt32Bits((float)a)
            + 7 * Fold((double)b) + 11 * BitConverter.SingleToInt32Bits((float)b)
            + 13 * Fold((double)Int128.MinValue);
    }

    public static int UnsignedFloats(int x)
    {
        var a = ((UInt128)(uint)x << 96) + 0x123456789ABCDEFUL;
        var b = ((UInt128)1 << 120) + ((UInt128)1 << 96) + (UInt128)x;
        return Fold((double)a) + 3 * BitConverter.SingleToInt32Bits((float)a)
            + 7 * Fold((double)b) + 11 * BitConverter.SingleToInt32Bits((float)b)
            + 13 * Fold((double)UInt128.MaxValue) + 17 * BitConverter.SingleToInt32Bits((float)UInt128.MaxValue);
    }

    public static int Special(int x)
    {
        double a = x == 0 ? double.NaN : x == 1 ? double.PositiveInfinity :
            x == -1 ? double.NegativeInfinity : x > 0 ? 1.7014118346046923e38 : -1.7014118346046923e38;
        int h = (int)((UInt128)(Int128)a % 4294967291U);
        h += 3 * (int)((UInt128)a % 4294967291U);
        try { h += 7 * (int)((UInt128)checked((Int128)a) % 4294967291U); }
        catch (OverflowException) { h += 13; }
        try { h += 11 * (int)(checked((UInt128)a) % 4294967291U); }
        catch (OverflowException) { h += 19; }
        return h;
    }

    public static int Fractions(int x)
    {
        float a = x - 0.875f;
        double b = x * 7.8125e27 + 10.99;
        int h = (int)((UInt128)(Int128)b % 4294967291U);
        h += 3 * (int)((UInt128)b % 4294967291U);
        h += 5 * (int)(Int128)a + 7 * (int)(UInt128)a;
        try { h += 11 * (int)checked((Int128)a); }
        catch (OverflowException) { h += 13; }
        try { h += 17 * (int)checked((UInt128)a); }
        catch (OverflowException) { h += 19; }
        return h;
    }

    public static int HalfBits(int x)
    {
        var s = (Int128)x * 2049;
        var u = (UInt128)(uint)x * 2051;
        return BitConverter.HalfToUInt16Bits((Half)s)
            + 65536 * BitConverter.HalfToUInt16Bits((Half)u);
    }

    public static int SignedNative(int x)
    {
        var a = (Int128)(nint)x;
        var b = (Int128)(nuint)x;
        int h = (int)(nint)(a + b) + 3 * (int)(nuint)a;
        try { h += 5 * (int)checked((nint)b); }
        catch (OverflowException) { h += 7; }
        try { h += 11 * (int)checked((nuint)a); }
        catch (OverflowException) { h += 13; }
        return h + (int)(b >> 32);
    }

    public static int UnsignedNative(int x)
    {
        var a = (UInt128)(nint)x;
        var b = (UInt128)(nuint)x;
        int h = (int)(nint)(a + b) + 3 * (int)(nuint)a;
        try { h += 5 * (int)checked((nint)b); }
        catch (OverflowException) { h += 7; }
        try { h += 11 * (int)checked((nuint)a); }
        catch (OverflowException) { h += 13; }
        try { h += 17 * (int)checked((UInt128)(nint)x); }
        catch (OverflowException) { h += 19; }
        return h + (int)(a >> 96);
    }

    public static int SignedInstance(int x)
    {
        Int128 a = new Int128((ulong)x, 0x0123456789abcdefUL);
        var b = (Int128)x << 64;
        return a.CompareTo(b) + 3 * b.CompareTo(a) + 7 * a.CompareTo(a)
            + (a.Equals(b) ? 11 : 13) + (b.Equals(b) ? 17 : 19)
            + (int)(a >> 64) * 23 + (int)a;
    }

    public static int UnsignedInstance(int x)
    {
        UInt128 a = new UInt128((ulong)x, 0x0123456789abcdefUL);
        var b = (UInt128)(uint)x << 64;
        return a.CompareTo(b) + 3 * b.CompareTo(a) + 7 * a.CompareTo(a)
            + (a.Equals(b) ? 11 : 13) + (b.Equals(b) ? 17 : 19)
            + (int)(a >> 64) * 23 + (int)a;
    }

    public static int Pairs(int x)
    {
        var a = new Int128((ulong)(x + 1), (ulong)x) + Int128.One;
        var b = new UInt128((ulong)(x + 2), (ulong)x) + UInt128.One;
        return (int)(a >> 64) + 3 * (int)(b >> 64) + 5 * (int)a + 7 * (int)b;
    }
}
