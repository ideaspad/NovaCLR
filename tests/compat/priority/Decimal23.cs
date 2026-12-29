using System;

public static class Decimal23Cases
{
    private static int Fold(decimal value)
    {
        var bits = decimal.GetBits(value);
        return bits[0] ^ (bits[1] * 17) ^ (bits[2] * 37) ^ bits[3];
    }

    public static int Signed(int x)
    {
        decimal high = new decimal(x, -7, int.MinValue, x < 0, 0);
        decimal fraction = new decimal(77123, x, 331, x > 0, 4);
        Int128 a = (Int128)high;
        Int128 b = (Int128)fraction;
        return Fold((decimal)a) + Fold((decimal)b) * 31 + (int)a;
    }

    public static int Unsigned(int x)
    {
        decimal high = new decimal(x, -7, -1, false, 0);
        UInt128 a = (UInt128)high;
        UInt128 b = (UInt128)new decimal(87, x, 7, false, 8);
        return Fold((decimal)a) ^ Fold((decimal)b) ^ (int)b;
    }

    public static int Overflow(int x)
    {
        decimal a = x < 0 ? -0.99m : -1.01m;
        int h = 0;
        try { h = (int)(UInt128)a; }
        catch (OverflowException) { h += 5; }
        long b = x >= 0 ? long.MaxValue : long.MinValue;
        try { h += Fold((decimal)Math.BigMul(b, b)); }
        catch (OverflowException) { h += 7; }
        try { h += Fold((decimal)Math.BigMul((ulong)b, (ulong)b)); }
        catch (OverflowException) { h += 11; }
        return h;
    }

    public static int HalfDecimal(int x)
    {
        decimal a = new decimal(x & 65535, 0, 0, x < 0, 1);
        int h = BitConverter.HalfToUInt16Bits((Half)a);
        h ^= BitConverter.HalfToUInt16Bits((Half)(a * 10000m));
        return h + Fold((decimal)BitConverter.UInt16BitsToHalf((ushort)(0x3001 + (x & 2047))));
    }

    public static int HalfSpecial(int x)
    {
        Half first = BitConverter.UInt16BitsToHalf((ushort)(x & 65535));
        try { return Fold((decimal)first); }
        catch (OverflowException) { return 171; }
    }

    public static int HalfFloat(int x)
    {
        float a = (x % 65534) * 1.25f;
        int h = BitConverter.HalfToUInt16Bits((Half)a);
        Half subnormal = BitConverter.UInt16BitsToHalf((ushort)(x & 1023));
        h ^= BitConverter.SingleToInt32Bits((float)subnormal);
        return h ^ (int)((double)subnormal * 1000000000);
    }

    public static int Signedness(int x)
    {
        Int128 a = x;
        UInt128 b = (UInt128)a;
        int h = (int)(Int128)b;
        try { h ^= (int)checked((UInt128)a); }
        catch (OverflowException) { h += 33; }
        try { h += (int)checked((Int128)b); }
        catch (OverflowException) { h += 77; }
        return h;
    }

    public static int Int128sbyte(int x)
    {
        int h = 0;
        Int128 asbyte = (Int128)(sbyte)x;
        h = h * 31 + (int)(sbyte)asbyte;
        Int128 abyte = (Int128)(byte)x;
        h = h * 31 + (int)(byte)abyte;
        Int128 achar = (Int128)(char)x;
        h = h * 31 + (int)(char)achar;
        return h;
    }

    public static int Int128short(int x)
    {
        int h = 0;
        Int128 ashort = (Int128)(short)x;
        h = h * 31 + (int)(short)ashort;
        Int128 aushort = (Int128)(ushort)x;
        h = h * 31 + (int)(ushort)aushort;
        Int128 aint = (Int128)(int)x;
        h = h * 31 + (int)(int)aint;
        return h;
    }

    public static int Int128uint(int x)
    {
        int h = 0;
        Int128 auint = (Int128)(uint)x;
        h = h * 31 + (int)(uint)auint;
        Int128 along = (Int128)(long)x;
        h = h * 31 + (int)(long)along;
        Int128 aulong = (Int128)(ulong)x;
        h = h * 31 + (int)(ulong)aulong;
        return h;
    }

    public static int Int128Checked(int x)
    {
        Int128 a = (Int128)x;
        int h = 0;
        try { h = h * 31 + (int)checked((sbyte)a); }
        catch (OverflowException) { h -= 31; }
        try { h = h * 31 + (int)checked((byte)a); }
        catch (OverflowException) { h -= 31; }
        try { h = h * 31 + (int)checked((char)a); }
        catch (OverflowException) { h -= 31; }
        try { h = h * 31 + (int)checked((short)a); }
        catch (OverflowException) { h -= 31; }
        try { h = h * 31 + (int)checked((ushort)a); }
        catch (OverflowException) { h -= 31; }
        try { h = h * 31 + (int)checked((int)a); }
        catch (OverflowException) { h -= 31; }
        try { h = h * 31 + (int)checked((uint)a); }
        catch (OverflowException) { h -= 31; }
        try { h = h * 31 + (int)checked((long)a); }
        catch (OverflowException) { h -= 31; }
        try { h = h * 31 + (int)checked((ulong)a); }
        catch (OverflowException) { h -= 31; }
        return h;
    }

    public static int UInt128sbyte(int x)
    {
        int h = 0;
        UInt128 asbyte = (UInt128)(sbyte)x;
        h = h * 31 + (int)(sbyte)asbyte;
        try { h += (int)checked((UInt128)unchecked((sbyte)x)); }
        catch (OverflowException) { h -= 17; }
        UInt128 abyte = (UInt128)(byte)x;
        h = h * 31 + (int)(byte)abyte;
        UInt128 achar = (UInt128)(char)x;
        h = h * 31 + (int)(char)achar;
        return h;
    }

    public static int UInt128short(int x)
    {
        int h = 0;
        UInt128 ashort = (UInt128)(short)x;
        h = h * 31 + (int)(short)ashort;
        try { h += (int)checked((UInt128)unchecked((short)x)); }
        catch (OverflowException) { h -= 17; }
        UInt128 aushort = (UInt128)(ushort)x;
        h = h * 31 + (int)(ushort)aushort;
        UInt128 aint = (UInt128)(int)x;
        h = h * 31 + (int)(int)aint;
        try { h += (int)checked((UInt128)unchecked((int)x)); }
        catch (OverflowException) { h -= 17; }
        return h;
    }

    public static int UInt128uint(int x)
    {
        int h = 0;
        UInt128 auint = (UInt128)(uint)x;
        h = h * 31 + (int)(uint)auint;
        UInt128 along = (UInt128)(long)x;
        h = h * 31 + (int)(long)along;
        try { h += (int)checked((UInt128)unchecked((long)x)); }
        catch (OverflowException) { h -= 17; }
        UInt128 aulong = (UInt128)(ulong)x;
        h = h * 31 + (int)(ulong)aulong;
        return h;
    }

    public static int UInt128Checked(int x)
    {
        UInt128 a = (UInt128)x;
        int h = 0;
        try { h = h * 31 + (int)checked((sbyte)a); }
        catch (OverflowException) { h -= 31; }
        try { h = h * 31 + (int)checked((byte)a); }
        catch (OverflowException) { h -= 31; }
        try { h = h * 31 + (int)checked((char)a); }
        catch (OverflowException) { h -= 31; }
        try { h = h * 31 + (int)checked((short)a); }
        catch (OverflowException) { h -= 31; }
        try { h = h * 31 + (int)checked((ushort)a); }
        catch (OverflowException) { h -= 31; }
        try { h = h * 31 + (int)checked((int)a); }
        catch (OverflowException) { h -= 31; }
        try { h = h * 31 + (int)checked((uint)a); }
        catch (OverflowException) { h -= 31; }
        try { h = h * 31 + (int)checked((long)a); }
        catch (OverflowException) { h -= 31; }
        try { h = h * 31 + (int)checked((ulong)a); }
        catch (OverflowException) { h -= 31; }
        return h;
    }
}
