using System;
using System.Globalization;
using N = System.Runtime.InteropServices.NFloat;

public static class NFloat26Cases
{
    public static int DoubleConstructor(int x)
    {
        var n = new N((x % 5) + 0.125);
        return (int)(n.Value * 8);
    }

    public static int SingleConstructor(int x)
    {
        return (int)new N((x % 7) + 0.5f);
    }

    public static int TypedCompare(int x)
    {
        N a = x == 0 ? N.NaN : x == 1 ? N.NegativeZero : (N)(x % 5);
        N b = x <= 0 ? N.NaN : (N)0;
        return a.CompareTo(b) * 31 + b.CompareTo(a) * 7 + (a.Equals(b) ? 1 : 0);
    }

    public static int ObjectCompare(int x)
    {
        N a = x;
        int result = a.CompareTo(null) + (a.Equals(null) ? 16 : 0);
        try { result += a.CompareTo("wrong"); }
        catch (ArgumentException) { result += 2; }
        return result + (a.Equals("wrong") ? 8 : 0);
    }

    public static int Hash(int x)
    {
        N a = x == 0 ? N.NaN : x == 1 ? N.NegativeZero : (N)(x % 13);
        return a.GetHashCode();
    }

    public static int Pair(int x)
    {
        N a = (N)((x % 7) * 0.25);
        var pair = N.SinCos(a);
        var pi = N.SinCosPi(a);
        return (int)(pair.Sin * 100) + (int)(pair.Cos * 100) +
               (int)(pi.SinPi * 10) + (int)(pi.CosPi * 10);
    }

    public static int GenericCreate(int x)
    {
        N a = N.CreateChecked(x % 5);
        N b = N.CreateSaturating((x % 7) * 0.5f);
        N c = N.CreateTruncating((x % 17) * 0.25);
        return (int)(a * 7 + b * 2 + c * 4);
    }

    public static int GenericInteger(int x)
    {
        N a = (N)((x % 19) - 0.75);
        return N.ConvertToInteger<int>(a) + (int)N.ConvertToIntegerNative<long>(a) * 17;
    }

    public static int SaturatingInteger(int x)
    {
        N value = x == 0 ? N.NaN : x == 1 ? N.PositiveInfinity :
                  x == -1 ? N.NegativeInfinity : (N)x;
        return N.ConvertToInteger<byte>(value) + 3 * N.ConvertToIntegerNative<short>(value) +
               7 * N.ConvertToInteger<sbyte>(value) + 11 * N.ConvertToIntegerNative<ushort>(value);
    }

    public static int NumericAffixes(int x)
    {
        string s = x == 0 ? " 123 -" : x == 1 ? "(\u00a412.5)" :
                   x == -1 ? " 12 \u00a4" : x < 0 ? "12-\u00a4" : "-\u00a4 12";
        int score = N.TryParse(s, NumberStyles.Currency, null, out var a) ? (int)a : 7;
        return score + (N.TryParse(s, NumberStyles.Number, null, out var b) ? (int)b : 11);
    }

    public static int Decimal(int x)
    {
        decimal source = (x % 31) + 0.125m;
        N n = (N)source;
        int score = (decimal)n == source ? 1 : 0;
        try { score += (int)(decimal)N.PositiveInfinity; }
        catch (OverflowException) { score += 2; }
        return score + (int)(n * 8);
    }

    public static int Wide(int x)
    {
        N value = (N)((x % 11) + 0.75);
        Int128 signed = (Int128)value;
        UInt128 unsigned = (UInt128)N.Abs(value);
        return (int)(N)signed * 7 + (int)(N)unsigned;
    }

    public static int CheckedWide(int x)
    {
        N a = x == 0 ? N.NaN : x == 1 ? N.PositiveInfinity :
              x == -1 ? N.NegativeInfinity : (N)(x % 13);
        int result = 0;
        try { result += (int)checked((Int128)a); }
        catch (OverflowException) { result += 32; }
        try { result += (int)checked((UInt128)a); }
        catch (OverflowException) { result += 64; }
        return result;
    }

    public static int WideLimits(int x)
    {
        N a = N.ScaleB((N)1, x == 0 ? 64 : x == 1 ? 126 : x < 0 ? 127 : 128);
        return ((Int128)a == Int128.MaxValue ? 1 : 0) |
               ((UInt128)a == UInt128.MaxValue ? 2 : 0) |
               ((Int128)(-a) == Int128.MinValue ? 4 : 0) |
               ((UInt128)(-a) == 0 ? 8 : 0);
    }

    public static int ParseString(int x)
    {
        string s = x > 0 ? "1,234.5" : " -3.5 ";
        return (int)N.Parse(s) + (int)N.Parse(s, null) +
               (int)N.Parse(s, NumberStyles.Number) + (int)N.Parse(s, NumberStyles.Number, null);
    }

    public static int ParseSpan(int x)
    {
        ReadOnlySpan<char> chars = (x == 0 ? "-12.5E1" : "2.75").AsSpan();
        var array = new byte[4];
        array[0] = 49;
        array[1] = (byte)(x > 0 ? 51 : 50);
        array[2] = 46;
        array[3] = 53;
        ReadOnlySpan<byte> bytes = array;
        return (int)N.Parse(chars, null) + (int)N.Parse(bytes, null) +
               (int)N.Parse(chars, NumberStyles.Float, null) + (int)N.Parse(bytes, NumberStyles.Float, null);
    }

    public static int ParseFault(int x)
    {
        int score = x % 7;
        try { score += (int)N.Parse("0x10"); }
        catch (FormatException) { score += 8; }
        try { score += (int)N.Parse((string)null); }
        catch (ArgumentNullException) { score += 16; }
        try { score += (int)N.Parse("13", NumberStyles.HexNumber); }
        catch (ArgumentException) { score += 32; }
        return score;
    }

    public static int TryString(int x)
    {
        string s = x == 0 ? null : x == 1 ? "1.5" : x < 0 ? "abc" : "999";
        int score = N.TryParse(s, out var a) ? (int)a : 8;
        score += N.TryParse(s, null, out var b) ? (int)b : 16;
        score += N.TryParse(s, NumberStyles.Integer, null, out var c) ? (int)c : 32;
        return score + (int)c;
    }

    public static int TryChar(int x)
    {
        var s = (x == 0 ? "-4E1" : x < 0 ? "1..0" : "7").AsSpan();
        int score = N.TryParse(s, out var a) ? (int)a : 8;
        score += N.TryParse(s, null, out var b) ? (int)b : 16;
        score += N.TryParse(s, NumberStyles.Integer, null, out var c) ? (int)c : 32;
        return score + (int)c;
    }

    public static int TryBytes(int x)
    {
        ReadOnlySpan<byte> s = new byte[] { 49, (byte)(x < 0 ? 255 : 46), 53 };
        int score = N.TryParse(s, out var a) ? (int)a : 8;
        score += N.TryParse(s, null, out var b) ? (int)b : 16;
        score += N.TryParse(s, NumberStyles.Integer, null, out var c) ? (int)c : 32;
        return score + (int)c;
    }

    public static int Text(int x)
    {
        N n = (N)((x % 11) * 0.25);
        return n.ToString().Length + 7 * n.ToString("G").Length +
               31 * n.ToString((IFormatProvider)null).Length + 127 * n.ToString("F2", null).Length;
    }

    public static int Format(int x)
    {
        N n = (N)((x % 7) * 0.25);
        Span<char> chars = new char[x == 0 ? 1 : 12];
        Span<byte> bytes = new byte[x == 1 ? 1 : 12];
        int result = n.TryFormat(chars, out int c, "F2".AsSpan(), null) ? chars[c - 1] : 0;
        result += n.TryFormat(bytes, out int b, "F2".AsSpan(), null) ? bytes[b - 1] : 0;
        return result + 7 * c + 31 * b;
    }
}
