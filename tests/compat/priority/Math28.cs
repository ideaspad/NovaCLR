using System;
using System.Globalization;

public static class Math28Cases
{
    public static int ByteParse(int x)
    {
        string s = x == 0 ? "0" : x == 1 ? " +7 " : x == -1 ? "22" : x < 0 ? " 87" : "103";
        var chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 49, (byte)(x < 0 ? 48 : 50) };
        const NumberStyles style = NumberStyles.Integer;
        int result = (int)byte.Parse(s) + (int)byte.Parse(s, null) * 3;
        result += (int)byte.Parse(s, style) * 5 + (int)byte.Parse(s, style, null) * 7;
        result += (int)byte.Parse(chars, null) * 11 + (int)byte.Parse(chars, style, null) * 13;
        return result + (int)byte.Parse(bytes, null) * 17 + (int)byte.Parse(bytes, style, null) * 19;
    }

    public static int ByteTryParse(int x)
    {
        string s = x == 0 ? "" : x == 1 ? "-7" : x == -1 ? "1.25" : x < 0 ? " 17" : "3e1";
        var chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 49, (byte)(x < 0 ? 255 : 50) };
        const NumberStyles style = NumberStyles.Float;
        int a = byte.TryParse(s, out var v) ? (int)v : (int)v + 2;
        a += byte.TryParse(s, null, out v) ? 3 * (int)v : 3;
        a += byte.TryParse(s, style, null, out v) ? 5 * (int)v : 5;
        a += byte.TryParse(chars, out v) ? 7 * (int)v : 7;
        a += byte.TryParse(chars, null, out v) ? 11 * (int)v : 11;
        a += byte.TryParse(chars, style, null, out v) ? 13 * (int)v : 13;
        a += byte.TryParse(bytes, out v) ? 17 * (int)v : 17;
        a += byte.TryParse(bytes, null, out v) ? 19 * (int)v : 19;
        a += byte.TryParse(bytes, style, null, out v) ? 23 * (int)v : 23;
        return a + (int)v;
    }

    public static int SByteParse(int x)
    {
        string s = x == 0 ? "0" : x == 1 ? " +7 " : x == -1 ? "22" : x < 0 ? " 87" : "103";
        var chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 49, (byte)(x < 0 ? 48 : 50) };
        const NumberStyles style = NumberStyles.Integer;
        int result = (int)sbyte.Parse(s) + (int)sbyte.Parse(s, null) * 3;
        result += (int)sbyte.Parse(s, style) * 5 + (int)sbyte.Parse(s, style, null) * 7;
        result += (int)sbyte.Parse(chars, null) * 11 + (int)sbyte.Parse(chars, style, null) * 13;
        return result + (int)sbyte.Parse(bytes, null) * 17 + (int)sbyte.Parse(bytes, style, null) * 19;
    }

    public static int SByteTryParse(int x)
    {
        string s = x == 0 ? "" : x == 1 ? "-7" : x == -1 ? "1.25" : x < 0 ? " 17" : "3e1";
        var chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 49, (byte)(x < 0 ? 255 : 50) };
        const NumberStyles style = NumberStyles.Float;
        int a = sbyte.TryParse(s, out var v) ? (int)v : (int)v + 2;
        a += sbyte.TryParse(s, null, out v) ? 3 * (int)v : 3;
        a += sbyte.TryParse(s, style, null, out v) ? 5 * (int)v : 5;
        a += sbyte.TryParse(chars, out v) ? 7 * (int)v : 7;
        a += sbyte.TryParse(chars, null, out v) ? 11 * (int)v : 11;
        a += sbyte.TryParse(chars, style, null, out v) ? 13 * (int)v : 13;
        a += sbyte.TryParse(bytes, out v) ? 17 * (int)v : 17;
        a += sbyte.TryParse(bytes, null, out v) ? 19 * (int)v : 19;
        a += sbyte.TryParse(bytes, style, null, out v) ? 23 * (int)v : 23;
        return a + (int)v;
    }

    public static int Int16Parse(int x)
    {
        string s = x == 0 ? "0" : x == 1 ? " +7 " : x == -1 ? "22" : x < 0 ? " 87" : "103";
        var chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 49, (byte)(x < 0 ? 48 : 50) };
        const NumberStyles style = NumberStyles.Integer;
        int result = (int)short.Parse(s) + (int)short.Parse(s, null) * 3;
        result += (int)short.Parse(s, style) * 5 + (int)short.Parse(s, style, null) * 7;
        result += (int)short.Parse(chars, null) * 11 + (int)short.Parse(chars, style, null) * 13;
        return result + (int)short.Parse(bytes, null) * 17 + (int)short.Parse(bytes, style, null) * 19;
    }

    public static int Int16TryParse(int x)
    {
        string s = x == 0 ? "" : x == 1 ? "-7" : x == -1 ? "1.25" : x < 0 ? " 17" : "3e1";
        var chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 49, (byte)(x < 0 ? 255 : 50) };
        const NumberStyles style = NumberStyles.Float;
        int a = short.TryParse(s, out var v) ? (int)v : (int)v + 2;
        a += short.TryParse(s, null, out v) ? 3 * (int)v : 3;
        a += short.TryParse(s, style, null, out v) ? 5 * (int)v : 5;
        a += short.TryParse(chars, out v) ? 7 * (int)v : 7;
        a += short.TryParse(chars, null, out v) ? 11 * (int)v : 11;
        a += short.TryParse(chars, style, null, out v) ? 13 * (int)v : 13;
        a += short.TryParse(bytes, out v) ? 17 * (int)v : 17;
        a += short.TryParse(bytes, null, out v) ? 19 * (int)v : 19;
        a += short.TryParse(bytes, style, null, out v) ? 23 * (int)v : 23;
        return a + (int)v;
    }

    public static int UInt16Parse(int x)
    {
        string s = x == 0 ? "0" : x == 1 ? " +7 " : x == -1 ? "22" : x < 0 ? " 87" : "103";
        var chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 49, (byte)(x < 0 ? 48 : 50) };
        const NumberStyles style = NumberStyles.Integer;
        int result = (int)ushort.Parse(s) + (int)ushort.Parse(s, null) * 3;
        result += (int)ushort.Parse(s, style) * 5 + (int)ushort.Parse(s, style, null) * 7;
        result += (int)ushort.Parse(chars, null) * 11 + (int)ushort.Parse(chars, style, null) * 13;
        return result + (int)ushort.Parse(bytes, null) * 17 + (int)ushort.Parse(bytes, style, null) * 19;
    }

    public static int UInt16TryParse(int x)
    {
        string s = x == 0 ? "" : x == 1 ? "-7" : x == -1 ? "1.25" : x < 0 ? " 17" : "3e1";
        var chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 49, (byte)(x < 0 ? 255 : 50) };
        const NumberStyles style = NumberStyles.Float;
        int a = ushort.TryParse(s, out var v) ? (int)v : (int)v + 2;
        a += ushort.TryParse(s, null, out v) ? 3 * (int)v : 3;
        a += ushort.TryParse(s, style, null, out v) ? 5 * (int)v : 5;
        a += ushort.TryParse(chars, out v) ? 7 * (int)v : 7;
        a += ushort.TryParse(chars, null, out v) ? 11 * (int)v : 11;
        a += ushort.TryParse(chars, style, null, out v) ? 13 * (int)v : 13;
        a += ushort.TryParse(bytes, out v) ? 17 * (int)v : 17;
        a += ushort.TryParse(bytes, null, out v) ? 19 * (int)v : 19;
        a += ushort.TryParse(bytes, style, null, out v) ? 23 * (int)v : 23;
        return a + (int)v;
    }

    public static int Int32Parse(int x)
    {
        string s = x == 0 ? "0" : x == 1 ? " +7 " : x == -1 ? "22" : x < 0 ? " 87" : "103";
        var chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 49, (byte)(x < 0 ? 48 : 50) };
        const NumberStyles style = NumberStyles.Integer;
        int result = (int)int.Parse(s) + (int)int.Parse(s, null) * 3;
        result += (int)int.Parse(s, style) * 5 + (int)int.Parse(s, style, null) * 7;
        result += (int)int.Parse(chars, null) * 11 + (int)int.Parse(chars, style, null) * 13;
        return result + (int)int.Parse(bytes, null) * 17 + (int)int.Parse(bytes, style, null) * 19;
    }

    public static int Int32TryParse(int x)
    {
        string s = x == 0 ? "" : x == 1 ? "-7" : x == -1 ? "1.25" : x < 0 ? " 17" : "3e1";
        var chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 49, (byte)(x < 0 ? 255 : 50) };
        const NumberStyles style = NumberStyles.Float;
        int a = int.TryParse(s, out var v) ? (int)v : (int)v + 2;
        a += int.TryParse(s, null, out v) ? 3 * (int)v : 3;
        a += int.TryParse(s, style, null, out v) ? 5 * (int)v : 5;
        a += int.TryParse(chars, out v) ? 7 * (int)v : 7;
        a += int.TryParse(chars, null, out v) ? 11 * (int)v : 11;
        a += int.TryParse(chars, style, null, out v) ? 13 * (int)v : 13;
        a += int.TryParse(bytes, out v) ? 17 * (int)v : 17;
        a += int.TryParse(bytes, null, out v) ? 19 * (int)v : 19;
        a += int.TryParse(bytes, style, null, out v) ? 23 * (int)v : 23;
        return a + (int)v;
    }

    public static int UInt32Parse(int x)
    {
        string s = x == 0 ? "0" : x == 1 ? " +7 " : x == -1 ? "22" : x < 0 ? " 87" : "103";
        var chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 49, (byte)(x < 0 ? 48 : 50) };
        const NumberStyles style = NumberStyles.Integer;
        int result = (int)uint.Parse(s) + (int)uint.Parse(s, null) * 3;
        result += (int)uint.Parse(s, style) * 5 + (int)uint.Parse(s, style, null) * 7;
        result += (int)uint.Parse(chars, null) * 11 + (int)uint.Parse(chars, style, null) * 13;
        return result + (int)uint.Parse(bytes, null) * 17 + (int)uint.Parse(bytes, style, null) * 19;
    }

    public static int UInt32TryParse(int x)
    {
        string s = x == 0 ? "" : x == 1 ? "-7" : x == -1 ? "1.25" : x < 0 ? " 17" : "3e1";
        var chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 49, (byte)(x < 0 ? 255 : 50) };
        const NumberStyles style = NumberStyles.Float;
        int a = uint.TryParse(s, out var v) ? (int)v : (int)v + 2;
        a += uint.TryParse(s, null, out v) ? 3 * (int)v : 3;
        a += uint.TryParse(s, style, null, out v) ? 5 * (int)v : 5;
        a += uint.TryParse(chars, out v) ? 7 * (int)v : 7;
        a += uint.TryParse(chars, null, out v) ? 11 * (int)v : 11;
        a += uint.TryParse(chars, style, null, out v) ? 13 * (int)v : 13;
        a += uint.TryParse(bytes, out v) ? 17 * (int)v : 17;
        a += uint.TryParse(bytes, null, out v) ? 19 * (int)v : 19;
        a += uint.TryParse(bytes, style, null, out v) ? 23 * (int)v : 23;
        return a + (int)v;
    }

    public static int Int64Parse(int x)
    {
        string s = x == 0 ? "0" : x == 1 ? " +7 " : x == -1 ? "22" : x < 0 ? " 87" : "103";
        var chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 49, (byte)(x < 0 ? 48 : 50) };
        const NumberStyles style = NumberStyles.Integer;
        int result = (int)long.Parse(s) + (int)long.Parse(s, null) * 3;
        result += (int)long.Parse(s, style) * 5 + (int)long.Parse(s, style, null) * 7;
        result += (int)long.Parse(chars, null) * 11 + (int)long.Parse(chars, style, null) * 13;
        return result + (int)long.Parse(bytes, null) * 17 + (int)long.Parse(bytes, style, null) * 19;
    }

    public static int Int64TryParse(int x)
    {
        string s = x == 0 ? "" : x == 1 ? "-7" : x == -1 ? "1.25" : x < 0 ? " 17" : "3e1";
        var chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 49, (byte)(x < 0 ? 255 : 50) };
        const NumberStyles style = NumberStyles.Float;
        int a = long.TryParse(s, out var v) ? (int)v : (int)v + 2;
        a += long.TryParse(s, null, out v) ? 3 * (int)v : 3;
        a += long.TryParse(s, style, null, out v) ? 5 * (int)v : 5;
        a += long.TryParse(chars, out v) ? 7 * (int)v : 7;
        a += long.TryParse(chars, null, out v) ? 11 * (int)v : 11;
        a += long.TryParse(chars, style, null, out v) ? 13 * (int)v : 13;
        a += long.TryParse(bytes, out v) ? 17 * (int)v : 17;
        a += long.TryParse(bytes, null, out v) ? 19 * (int)v : 19;
        a += long.TryParse(bytes, style, null, out v) ? 23 * (int)v : 23;
        return a + (int)v;
    }

    public static int UInt64Parse(int x)
    {
        string s = x == 0 ? "0" : x == 1 ? " +7 " : x == -1 ? "22" : x < 0 ? " 87" : "103";
        var chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 49, (byte)(x < 0 ? 48 : 50) };
        const NumberStyles style = NumberStyles.Integer;
        int result = (int)ulong.Parse(s) + (int)ulong.Parse(s, null) * 3;
        result += (int)ulong.Parse(s, style) * 5 + (int)ulong.Parse(s, style, null) * 7;
        result += (int)ulong.Parse(chars, null) * 11 + (int)ulong.Parse(chars, style, null) * 13;
        return result + (int)ulong.Parse(bytes, null) * 17 + (int)ulong.Parse(bytes, style, null) * 19;
    }

    public static int UInt64TryParse(int x)
    {
        string s = x == 0 ? "" : x == 1 ? "-7" : x == -1 ? "1.25" : x < 0 ? " 17" : "3e1";
        var chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 49, (byte)(x < 0 ? 255 : 50) };
        const NumberStyles style = NumberStyles.Float;
        int a = ulong.TryParse(s, out var v) ? (int)v : (int)v + 2;
        a += ulong.TryParse(s, null, out v) ? 3 * (int)v : 3;
        a += ulong.TryParse(s, style, null, out v) ? 5 * (int)v : 5;
        a += ulong.TryParse(chars, out v) ? 7 * (int)v : 7;
        a += ulong.TryParse(chars, null, out v) ? 11 * (int)v : 11;
        a += ulong.TryParse(chars, style, null, out v) ? 13 * (int)v : 13;
        a += ulong.TryParse(bytes, out v) ? 17 * (int)v : 17;
        a += ulong.TryParse(bytes, null, out v) ? 19 * (int)v : 19;
        a += ulong.TryParse(bytes, style, null, out v) ? 23 * (int)v : 23;
        return a + (int)v;
    }

    public static int HalfParse(int x)
    {
        string s = x == 0 ? "0" : x == 1 ? " +7 " : x == -1 ? "22" : x < 0 ? " 87" : "103";
        var chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 49, (byte)(x < 0 ? 48 : 50) };
        const NumberStyles style = NumberStyles.Integer;
        int result = (int)Half.Parse(s) + (int)Half.Parse(s, null) * 3;
        result += (int)Half.Parse(s, style) * 5 + (int)Half.Parse(s, style, null) * 7;
        result += (int)Half.Parse(chars, null) * 11 + (int)Half.Parse(chars, style, null) * 13;
        return result + (int)Half.Parse(bytes, null) * 17 + (int)Half.Parse(bytes, style, null) * 19;
    }

    public static int HalfTryParse(int x)
    {
        string s = x == 0 ? "" : x == 1 ? "-7" : x == -1 ? "1.25" : x < 0 ? " 17" : "3e1";
        var chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 49, (byte)(x < 0 ? 255 : 50) };
        const NumberStyles style = NumberStyles.Float;
        int a = Half.TryParse(s, out var v) ? (int)v : (int)v + 2;
        a += Half.TryParse(s, null, out v) ? 3 * (int)v : 3;
        a += Half.TryParse(s, style, null, out v) ? 5 * (int)v : 5;
        a += Half.TryParse(chars, out v) ? 7 * (int)v : 7;
        a += Half.TryParse(chars, null, out v) ? 11 * (int)v : 11;
        a += Half.TryParse(chars, style, null, out v) ? 13 * (int)v : 13;
        a += Half.TryParse(bytes, out v) ? 17 * (int)v : 17;
        a += Half.TryParse(bytes, null, out v) ? 19 * (int)v : 19;
        a += Half.TryParse(bytes, style, null, out v) ? 23 * (int)v : 23;
        return a + (int)v;
    }

    public static int SingleParse(int x)
    {
        string s = x == 0 ? "0" : x == 1 ? " +7 " : x == -1 ? "22" : x < 0 ? " 87" : "103";
        var chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 49, (byte)(x < 0 ? 48 : 50) };
        const NumberStyles style = NumberStyles.Integer;
        int result = (int)float.Parse(s) + (int)float.Parse(s, null) * 3;
        result += (int)float.Parse(s, style) * 5 + (int)float.Parse(s, style, null) * 7;
        result += (int)float.Parse(chars, null) * 11 + (int)float.Parse(chars, style, null) * 13;
        return result + (int)float.Parse(bytes, null) * 17 + (int)float.Parse(bytes, style, null) * 19;
    }

    public static int SingleTryParse(int x)
    {
        string s = x == 0 ? "" : x == 1 ? "-7" : x == -1 ? "1.25" : x < 0 ? " 17" : "3e1";
        var chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 49, (byte)(x < 0 ? 255 : 50) };
        const NumberStyles style = NumberStyles.Float;
        int a = float.TryParse(s, out var v) ? (int)v : (int)v + 2;
        a += float.TryParse(s, null, out v) ? 3 * (int)v : 3;
        a += float.TryParse(s, style, null, out v) ? 5 * (int)v : 5;
        a += float.TryParse(chars, out v) ? 7 * (int)v : 7;
        a += float.TryParse(chars, null, out v) ? 11 * (int)v : 11;
        a += float.TryParse(chars, style, null, out v) ? 13 * (int)v : 13;
        a += float.TryParse(bytes, out v) ? 17 * (int)v : 17;
        a += float.TryParse(bytes, null, out v) ? 19 * (int)v : 19;
        a += float.TryParse(bytes, style, null, out v) ? 23 * (int)v : 23;
        return a + (int)v;
    }

    public static int DoubleParse(int x)
    {
        string s = x == 0 ? "0" : x == 1 ? " +7 " : x == -1 ? "22" : x < 0 ? " 87" : "103";
        var chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 49, (byte)(x < 0 ? 48 : 50) };
        const NumberStyles style = NumberStyles.Integer;
        int result = (int)double.Parse(s) + (int)double.Parse(s, null) * 3;
        result += (int)double.Parse(s, style) * 5 + (int)double.Parse(s, style, null) * 7;
        result += (int)double.Parse(chars, null) * 11 + (int)double.Parse(chars, style, null) * 13;
        return result + (int)double.Parse(bytes, null) * 17 + (int)double.Parse(bytes, style, null) * 19;
    }

    public static int DoubleTryParse(int x)
    {
        string s = x == 0 ? "" : x == 1 ? "-7" : x == -1 ? "1.25" : x < 0 ? " 17" : "3e1";
        var chars = s.AsSpan();
        ReadOnlySpan<byte> bytes = new byte[] { 49, (byte)(x < 0 ? 255 : 50) };
        const NumberStyles style = NumberStyles.Float;
        int a = double.TryParse(s, out var v) ? (int)v : (int)v + 2;
        a += double.TryParse(s, null, out v) ? 3 * (int)v : 3;
        a += double.TryParse(s, style, null, out v) ? 5 * (int)v : 5;
        a += double.TryParse(chars, out v) ? 7 * (int)v : 7;
        a += double.TryParse(chars, null, out v) ? 11 * (int)v : 11;
        a += double.TryParse(chars, style, null, out v) ? 13 * (int)v : 13;
        a += double.TryParse(bytes, out v) ? 17 * (int)v : 17;
        a += double.TryParse(bytes, null, out v) ? 19 * (int)v : 19;
        a += double.TryParse(bytes, style, null, out v) ? 23 * (int)v : 23;
        return a + (int)v;
    }

    public static int Radix(int x)
    {
        const NumberStyles hex = NumberStyles.HexNumber;
        const NumberStyles binary = NumberStyles.BinaryNumber;
        int a = sbyte.Parse("FF", hex) + short.Parse("8000", hex);
        a += int.Parse("FFFFFFFF", hex) + (int)long.Parse("FFFFFFFFFFFFFFFF", hex);
        a += ushort.Parse("1111111111111111", binary) + sbyte.Parse("10000000", binary);
        a += byte.TryParse(x == 0 ? "100000000" : "101", binary, null, out var v) ? v : 31;
        return a;
    }

    public static int IntegerLimits(int x)
    {
        int a = x % 7;
        try { a += byte.Parse("256"); } catch (OverflowException) { a += 1; }
        try { a += sbyte.Parse("-129"); } catch (OverflowException) { a += 2; }
        try { a += (int)uint.Parse("-1"); } catch (OverflowException) { a += 4; }
        try { a += (int)long.Parse("9223372036854775808"); } catch (OverflowException) { a += 8; }
        try { a += (int)ulong.Parse("18446744073709551616"); } catch (OverflowException) { a += 16; }
        try { a += int.Parse(" 123x "); } catch (FormatException) { a += 32; }
        try { a += int.Parse((string)null); } catch (ArgumentNullException) { a += 64; }
        try { a += int.Parse("1", NumberStyles.AllowBinarySpecifier | NumberStyles.AllowExponent); }
        catch (ArgumentException) { a += 128; }
        return a;
    }

    public static int DecimalScale(int x)
    {
        const NumberStyles style = NumberStyles.Any;
        int value = int.Parse("(1,024.00)", style, null);
        value += int.Parse("1.00e4", style, null);
        value += int.Parse("15-", style, null);
        value += uint.Parse("-0", style, null) == 0 ? 5 : 7;
        value += int.TryParse(x == 0 ? "1.1" : "1.25E2", style, null, out int parsed) ? parsed : -1;
        return value;
    }

    public static int RealLimits(int x)
    {
        string s = x == 0 ? "NaN" : x == 1 ? "1e50" : x == -1 ? "-Infinity" : x < 0 ? "-0" : "0.125";
        Half a = Half.Parse(s);
        float b = float.Parse(s);
        double c = double.Parse(s);
        return (Half.IsInfinity(a) ? 1 : 0) + (Single.IsInfinity(b) ? 2 : 0) +
               (Double.IsNaN(c) ? 4 : 0) + (Double.IsNegative(c) ? 8 : 0);
    }

    public static int UnsignedZero(int x)
    {
        string s = x == 0 ? "-0" : x == 1 ? "-0." : x == -1 ? "-0.0" : x < 0 ? "(0.0)" : "0.0";
        const NumberStyles style = NumberStyles.Any;
        int result = byte.TryParse(s, style, null, out byte a) ? 1 : a;
        result += ushort.TryParse(s.AsSpan(), style, null, out ushort b) ? 2 : b;
        result += uint.TryParse(s, style, null, out uint c) ? 4 : (int)c;
        try { result += 8 + (int)ulong.Parse(s, style, null); }
        catch (OverflowException) { result += 16; }
        return result;
    }

    public static int HalfMidpoints(int x)
    {
        string s = x == 0 ? "1.0004882812500000000001" : x == 1 ? "1.00048828125" :
            x == -1 ? "65519.999999999999999" : x < 0 ? "2.9802322387695312500001e-8" :
            "-2.98023223876953125e-8";
        Half v = Half.Parse(s);
        if (!Half.TryParse(s.AsSpan(), out Half a) || a != v) return -1;
        return (Half.IsInfinity(v) ? 1 : 0) + (Half.IsNegative(v) ? 2 : 0) +
               (v > (Half)1 ? 4 : 0) + (v == (Half)0 ? 8 : 0);
    }
}
