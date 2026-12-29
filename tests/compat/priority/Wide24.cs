using System;

public static class Wide24Cases
{
    // Reduce modulo 2^32 - 5 so that every 32-bit limb contributes to the int result.
    public static int SignedLimits(int x)
    {
        var a = Int128.MinValue + x;
        var b = Int128.MaxValue - x;
        return (int)((UInt128)(a) % 4294967291U) + 7 * (int)((UInt128)(b) % 4294967291U) + (int)Int128.NegativeOne;
    }

    public static int UnsignedLimits(int x)
    {
        var a = UInt128.MinValue + (UInt128)x;
        var b = UInt128.MaxValue - (UInt128)x;
        return (int)((UInt128)(a) % 4294967291U) + 7 * (int)((UInt128)(b) % 4294967291U);
    }

    public static int SignAndMagnitude(int x)
    {
        var a = (Int128)x << 88;
        var b = -a;
        var h = (int)((UInt128)(Int128.MinMagnitude(a, b)) % 4294967291U) + 3 * (int)((UInt128)(Int128.MaxMagnitude(b, a)) % 4294967291U);
        h += 7 * (int)((UInt128)(Int128.CopySign(19, a)) % 4294967291U) + 11 * (int)((UInt128)(Int128.Abs(a)) % 4294967291U);
        h += 13 * (int)((UInt128)(Int128.MaxMagnitude(Int128.MinValue, b)) % 4294967291U);
        return h + (Int128.IsNegative(a) ? 29 : 0) + (Int128.IsPositive(a) ? 47 : 0);
    }

    public static int SignedErrors(int x)
    {
        int h = x;
        var a = Int128.MinValue;
        try { h += (int)Int128.Abs(a); }
        catch (OverflowException) { h += 1; }
        try { h += (int)Int128.CopySign(a, Int128.One); }
        catch (OverflowException) { h += 2; }
        try { h += (int)Int128.Log2(a); }
        catch (ArgumentOutOfRangeException) { h += 4; }
        try { h += (int)(a / Int128.NegativeOne); }
        catch (OverflowException) { h += 8; }
        try { h += (int)(a % Int128.NegativeOne); }
        catch (OverflowException) { h += 16; }
        return h;
    }

    public static int SignedCompare(int x)
    {
        var a = ((Int128)x << 95) | 0xeca86421fedcba98UL;
        var b = ((Int128)x << 33) + 31;
        int h = (a < b ? 1 : 0) + (a > b ? 2 : 0) + (a <= b ? 4 : 0) + (a >= b ? 8 : 0);
        h += (a == b ? 16 : 0) + (a != b ? 32 : 0) + Int128.Sign((Int128)x) * 64;
        return h + (int)((UInt128)(Int128.Max(a, b)) % 4294967291U) + 3 * (int)((UInt128)(Int128.Min(a, b)) % 4294967291U)
            + 7 * (int)((UInt128)(Int128.Clamp(a, Int128.Zero, Int128.One)) % 4294967291U);
    }

    public static int SignedBits(int x)
    {
        var a = ((Int128)x << 95) | 0xeca86421fedcba98UL;
        var b = ((Int128)x << 33) + 31;
        return (int)((UInt128)(a & b) % 4294967291U) + 3 * (int)((UInt128)(a | b) % 4294967291U) + 7 * (int)((UInt128)(a ^ b) % 4294967291U) + 13 * (int)((UInt128)(~a) % 4294967291U);
    }

    public static int SignedShift(int x)
    {
        var a = ((Int128)x << 95) | 0xeca86421fedcba98UL;
        int h = (int)((UInt128)(a >> x) % 4294967291U) + 3 * (int)((UInt128)(a >>> x) % 4294967291U) + 5 * (int)((UInt128)(a << (x + 64)) % 4294967291U);
        h += 7 * (int)((UInt128)(Int128.RotateLeft(a, x + 64)) % 4294967291U) + 11 * (int)((UInt128)(Int128.RotateRight(a, x - 15)) % 4294967291U);
        return h + 13 * (int)((UInt128)(a >> (x + 64)) % 4294967291U);
    }

    public static int SignedCounts(int x)
    {
        var a = (Int128)x << 65;
        int h = (Int128.IsOddInteger((Int128)x) ? 1 : 0) + (Int128.IsEvenInteger(a) ? 2 : 0);
        h += (Int128.IsPow2(a) ? 4 : 0) + (int)Int128.LeadingZeroCount(a) * 8;
        h += (int)Int128.TrailingZeroCount(a) * 2048 + (int)Int128.PopCount(a) * 524288;
        return h + (int)Int128.Log2(a & Int128.MaxValue) * 16777216;
    }

    public static int SignedArithmetic(int x)
    {
        var a = ((Int128)x << 95) | 0xeca86421fedcba98UL;
        var b = ((Int128)x << 33) + 31;
        int h = (int)((UInt128)(a * b) % 4294967291U) + 3 * (int)((UInt128)(a / b) % 4294967291U) + 5 * (int)((UInt128)(a % b) % 4294967291U);
        h += 7 * (int)((UInt128)(++a) % 4294967291U) + 11 * (int)((UInt128)(--b) % 4294967291U);
        return h + 13 * (int)((UInt128)(-a) % 4294967291U) + 17 * (int)((UInt128)(+b) % 4294967291U);
    }

    public static int SignedChecked(int x)
    {
        var a = ((Int128)x << 95) | 0xeca86421fedcba98UL;
        var b = ((Int128)x << 33) + 31;
        int h = (int)((UInt128)(checked(a / b)) % 4294967291U);
        try { h += (int)((UInt128)(checked(a + a)) % 4294967291U); }
        catch (OverflowException) { h += 1; }
        try { h += (int)((UInt128)(checked(b - a)) % 4294967291U); }
        catch (OverflowException) { h += 2; }
        try { h += (int)((UInt128)(checked(a * b)) % 4294967291U); }
        catch (OverflowException) { h += 4; }
        try { h += (int)((UInt128)(checked(-a)) % 4294967291U); }
        catch (OverflowException) { h += 8; }
        return h;
    }

    public static int SignedBoundaryErrors(int x)
    {
        var a = Int128.MaxValue;
        var b = Int128.MinValue;
        int h = x;
        try { h += (int)((UInt128)(checked(++a)) % 4294967291U); }
        catch (OverflowException) { h += 1; }
        try { h += (int)((UInt128)(checked(--b)) % 4294967291U); }
        catch (OverflowException) { h += 2; }
        try { h += (int)((UInt128)(Int128.Clamp((Int128)x, a, b)) % 4294967291U); }
        catch (ArgumentException) { h += 4; }
        try { h += (int)((UInt128)(b / Int128.Zero) % 4294967291U); }
        catch (DivideByZeroException) { h += 8; }
        try { h += (int)((UInt128)(a % Int128.Zero) % 4294967291U); }
        catch (DivideByZeroException) { h += 16; }
        return h;
    }

    public static int UnsignedCompare(int x)
    {
        var a = ((UInt128)(uint)x << 96) | 0xeca86421fedcba98UL;
        var b = ((UInt128)(uint)x << 33) + 31;
        int h = (a < b ? 1 : 0) + (a > b ? 2 : 0) + (a <= b ? 4 : 0) + (a >= b ? 8 : 0);
        h += (a == b ? 16 : 0) + (a != b ? 32 : 0) + UInt128.Sign((UInt128)x) * 64;
        return h + (int)((UInt128)(UInt128.Max(a, b)) % 4294967291U) + 3 * (int)((UInt128)(UInt128.Min(a, b)) % 4294967291U)
            + 7 * (int)((UInt128)(UInt128.Clamp(a, UInt128.Zero, UInt128.One)) % 4294967291U);
    }

    public static int UnsignedBits(int x)
    {
        var a = ((UInt128)(uint)x << 96) | 0xeca86421fedcba98UL;
        var b = ((UInt128)(uint)x << 33) + 31;
        return (int)((UInt128)(a & b) % 4294967291U) + 3 * (int)((UInt128)(a | b) % 4294967291U) + 7 * (int)((UInt128)(a ^ b) % 4294967291U) + 13 * (int)((UInt128)(~a) % 4294967291U);
    }

    public static int UnsignedShift(int x)
    {
        var a = ((UInt128)(uint)x << 96) | 0xeca86421fedcba98UL;
        int h = (int)((UInt128)(a >> x) % 4294967291U) + 3 * (int)((UInt128)(a >>> x) % 4294967291U) + 5 * (int)((UInt128)(a << (x + 64)) % 4294967291U);
        h += 7 * (int)((UInt128)(UInt128.RotateLeft(a, x + 64)) % 4294967291U) + 11 * (int)((UInt128)(UInt128.RotateRight(a, x - 15)) % 4294967291U);
        return h + 13 * (int)((UInt128)(a >> (x + 64)) % 4294967291U);
    }

    public static int UnsignedCounts(int x)
    {
        var a = (UInt128)x << 65;
        int h = (UInt128.IsOddInteger((UInt128)x) ? 1 : 0) + (UInt128.IsEvenInteger(a) ? 2 : 0);
        h += (UInt128.IsPow2(a) ? 4 : 0) + (int)UInt128.LeadingZeroCount(a) * 8;
        h += (int)UInt128.TrailingZeroCount(a) * 2048 + (int)UInt128.PopCount(a) * 524288;
        return h + (int)UInt128.Log2(a & UInt128.MaxValue) * 16777216;
    }

    public static int UnsignedArithmetic(int x)
    {
        var a = ((UInt128)(uint)x << 96) | 0xeca86421fedcba98UL;
        var b = ((UInt128)(uint)x << 33) + 31;
        int h = (int)((UInt128)(a * b) % 4294967291U) + 3 * (int)((UInt128)(a / b) % 4294967291U) + 5 * (int)((UInt128)(a % b) % 4294967291U);
        h += 7 * (int)((UInt128)(++a) % 4294967291U) + 11 * (int)((UInt128)(--b) % 4294967291U);
        return h + 13 * (int)((UInt128)(-a) % 4294967291U) + 17 * (int)((UInt128)(+b) % 4294967291U);
    }

    public static int UnsignedChecked(int x)
    {
        var a = ((UInt128)(uint)x << 96) | 0xeca86421fedcba98UL;
        var b = ((UInt128)(uint)x << 33) + 31;
        int h = (int)((UInt128)(checked(a / b)) % 4294967291U);
        try { h += (int)((UInt128)(checked(a + a)) % 4294967291U); }
        catch (OverflowException) { h += 1; }
        try { h += (int)((UInt128)(checked(b - a)) % 4294967291U); }
        catch (OverflowException) { h += 2; }
        try { h += (int)((UInt128)(checked(a * b)) % 4294967291U); }
        catch (OverflowException) { h += 4; }
        try { h += (int)((UInt128)(checked(-a)) % 4294967291U); }
        catch (OverflowException) { h += 8; }
        return h;
    }

    public static int UnsignedBoundaryErrors(int x)
    {
        var a = UInt128.MaxValue;
        var b = UInt128.MinValue;
        int h = x;
        try { h += (int)((UInt128)(checked(++a)) % 4294967291U); }
        catch (OverflowException) { h += 1; }
        try { h += (int)((UInt128)(checked(--b)) % 4294967291U); }
        catch (OverflowException) { h += 2; }
        try { h += (int)((UInt128)(UInt128.Clamp((UInt128)x, a, b)) % 4294967291U); }
        catch (ArgumentException) { h += 4; }
        try { h += (int)((UInt128)(b / UInt128.Zero) % 4294967291U); }
        catch (DivideByZeroException) { h += 8; }
        try { h += (int)((UInt128)(a % UInt128.Zero) % 4294967291U); }
        catch (DivideByZeroException) { h += 16; }
        return h;
    }
}
