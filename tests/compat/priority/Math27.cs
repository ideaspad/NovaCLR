using System;

public static class Math27Cases
{
    public static int ByteConversions(int x)
    {
        var n = x;
        int result = unchecked((int)Byte.CreateSaturating(n) * 17 + (int)Byte.CreateTruncating(n));
        try { result ^= unchecked((int)Byte.CreateChecked(n)); }
        catch (OverflowException) { result ^= 0x357; }
        return result;
    }

    public static int SByteConversions(int x)
    {
        var n = x;
        int result = unchecked((int)SByte.CreateSaturating(n) * 17 + (int)SByte.CreateTruncating(n));
        try { result ^= unchecked((int)SByte.CreateChecked(n)); }
        catch (OverflowException) { result ^= 0x357; }
        return result;
    }

    public static int UInt16Conversions(int x)
    {
        var n = x;
        int result = unchecked((int)UInt16.CreateSaturating(n) * 17 + (int)UInt16.CreateTruncating(n));
        try { result ^= unchecked((int)UInt16.CreateChecked(n)); }
        catch (OverflowException) { result ^= 0x357; }
        return result;
    }

    public static int Int16Conversions(int x)
    {
        var n = x;
        int result = unchecked((int)Int16.CreateSaturating(n) * 17 + (int)Int16.CreateTruncating(n));
        try { result ^= unchecked((int)Int16.CreateChecked(n)); }
        catch (OverflowException) { result ^= 0x357; }
        return result;
    }

    public static int Int32Conversions(int x)
    {
        var n = (long)x * 2;
        int result = unchecked((int)Int32.CreateSaturating(n) * 17 + (int)Int32.CreateTruncating(n));
        try { result ^= unchecked((int)Int32.CreateChecked(n)); }
        catch (OverflowException) { result ^= 0x357; }
        return result;
    }

    public static int UInt32Conversions(int x)
    {
        var n = (long)x * 3;
        int result = unchecked((int)UInt32.CreateSaturating(n) * 17 + (int)UInt32.CreateTruncating(n));
        try { result ^= unchecked((int)UInt32.CreateChecked(n)); }
        catch (OverflowException) { result ^= 0x357; }
        return result;
    }

    public static int Int64Conversions(int x)
    {
        var n = (ulong)(uint)x << 32;
        int result = unchecked((int)Int64.CreateSaturating(n) * 17 + (int)Int64.CreateTruncating(n));
        try { result ^= unchecked((int)Int64.CreateChecked(n)); }
        catch (OverflowException) { result ^= 0x357; }
        return result;
    }

    public static int UInt64Conversions(int x)
    {
        var n = (long)x * 5;
        int result = unchecked((int)UInt64.CreateSaturating(n) * 17 + (int)UInt64.CreateTruncating(n));
        try { result ^= unchecked((int)UInt64.CreateChecked(n)); }
        catch (OverflowException) { result ^= 0x357; }
        return result;
    }

    public static int WideSigned(int x)
    {
        Int128 a = Int128.CreateChecked((long)x);
        Int128 b = Int128.CreateSaturating(unchecked((ulong)(uint)x << 32));
        Int128 c = Int128.CreateTruncating(x);
        return (a == c ? 2 : 0) + (b < 0 ? 8 : 0) + (int)(b >> 32) + (int)(a >> 64);
    }

    public static int WideUnsigned(int x)
    {
        UInt128 b = UInt128.CreateSaturating((long)x);
        UInt128 c = UInt128.CreateTruncating(x);
        int result = (int)b ^ (int)(c >> 64);
        try { result += (int)UInt128.CreateChecked(x); }
        catch (OverflowException) { result ^= 0x135; }
        return result;
    }

    public static int HalfConversions(int x)
    {
        var a = Half.CreateChecked(x);
        var b = Half.CreateSaturating((x % 17) + 0.75);
        var c = Half.CreateTruncating((x % 13) * 0.5f);
        return Half.ConvertToInteger<byte>(a) + 7 * Half.ConvertToIntegerNative<int>(b) + (int)c;
    }

    public static int SingleConversions(int x)
    {
        var a = Single.CreateChecked(x);
        var b = Single.CreateSaturating((x % 17) + 0.75);
        var c = Single.CreateTruncating((x % 13) * 0.5f);
        return Single.ConvertToInteger<byte>(a) + 7 * Single.ConvertToIntegerNative<int>(b) + (int)c;
    }

    public static int DoubleConversions(int x)
    {
        var a = Double.CreateChecked(x);
        var b = Double.CreateSaturating((x % 17) + 0.75);
        var c = Double.CreateTruncating((x % 13) * 0.5f);
        return Double.ConvertToInteger<byte>(a) + 7 * Double.ConvertToIntegerNative<int>(b) + (int)c;
    }

    public static int FloatingLimits(int x)
    {
        double a = x == 0 ? double.NaN : x == 1 ? double.PositiveInfinity :
                   x == -1 ? double.NegativeInfinity : x * 3.5;
        return double.ConvertToInteger<short>(a) ^ double.ConvertToIntegerNative<int>(a) ^
               Single.ConvertToInteger<ushort>((float)a) ^ Half.ConvertToInteger<sbyte>((Half)a);
    }

    public static int FloatingToInteger(int x)
    {
        double n = (x * 2.75) - 0.5;
        int result = Byte.CreateTruncating(n) + Int16.CreateSaturating(n);
        try { result ^= Int32.CreateChecked(n); }
        catch (OverflowException) { result ^= 0x123; }
        return result;
    }
}
