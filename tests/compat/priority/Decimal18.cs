using System;
using System.Globalization;

public static class Decimal18Cases
{
    private static int Bits(decimal d)
    {
        int[] a = decimal.GetBits(d);
        return unchecked(((a[0] * 31 + a[1]) * 31 + a[2]) * 31 + a[3]);
    }

    private static int Hash(string s)
    {
        int n = s.Length;
        for (int i = 0; i < s.Length; i++) n = unchecked(n * 31 + s[i]);
        return n;
    }

    public static int Parse(int x)
    {
        decimal a = decimal.Parse(x < 0 ? "-0.000" : " 12,345.600- ");
        decimal b = decimal.Parse("1.23400e-4", NumberStyles.Float);
        decimal c = decimal.Parse("0.00000000000000000000000000015", null);
        decimal d = decimal.Parse("(123,456.789)", NumberStyles.Any, null);
        return Bits(a) ^ Bits(b) ^ Bits(c) ^ Bits(d);
    }

    public static int ParsePrecision(int x)
    {
        var s = x < 0 ? "79228162514264337593543950335.4" : "12345678901234567890123456789.50000";
        return Bits(decimal.Parse(s)) ^ Bits(decimal.Parse("-1e-99999", NumberStyles.Float));
    }

    public static int Attempt(int x)
    {
        string s = x < 0 ? null : "1e27";
        bool ok = decimal.TryParse(s, NumberStyles.Float, null, out decimal a);
        bool first = decimal.TryParse(" 42.500 ", null, out decimal b);
        decimal c = 7m;
        bool second = decimal.TryParse("79228162514264337593543950336", out c);
        return (ok ? 1 : 0) + (first ? 2 : 0) + (second ? 4 : 0) + Bits(a) + Bits(b) + Bits(c);
    }

    public static int Characters(int x)
    {
        ReadOnlySpan<char> text = x < 0 ? "-17.250" : "1234.5";
        decimal a = decimal.Parse(text, null);
        decimal b = decimal.Parse(text, NumberStyles.Number, null);
        if (!decimal.TryParse(text, out decimal c)) return -1;
        if (!decimal.TryParse(text, null, out decimal d)) return -2;
        if (!decimal.TryParse(text, NumberStyles.Number, null, out decimal e)) return -3;
        return unchecked(Bits(a) + Bits(b) + Bits(c) + Bits(d) + Bits(e));
    }

    public static int Utf8(int x)
    {
        var bytes = new byte[4];
        bytes[0] = x < 0 ? (byte)45 : (byte)43;
        bytes[1] = 49;
        bytes[2] = 46;
        bytes[3] = 53;
        ReadOnlySpan<byte> text = bytes;
        decimal a = decimal.Parse(text, null);
        decimal b = decimal.Parse(text, NumberStyles.Number, null);
        if (!decimal.TryParse(text, out decimal c)) return -1;
        if (!decimal.TryParse(text, null, out decimal d)) return -2;
        if (!decimal.TryParse(text, NumberStyles.Number, null, out decimal e)) return -3;
        return unchecked(Bits(a) + Bits(b) + Bits(c) + Bits(d) + Bits(e));
    }

    public static int Format(int x)
    {
        decimal a = new decimal(x, 321, 0, x < 0, 13);
        return Hash(a.ToString("F1")) ^ Hash(a.ToString("P", null)) ^ Hash(a.ToString("N4")) ^
               Hash(a.ToString("C3")) ^ Hash(a.ToString((IFormatProvider)null)) ^ (int)a.GetTypeCode();
    }

    public static int Scientific(int x)
    {
        decimal a = x < 0 ? -0.000022500m : 9.950m;
        return Hash(a.ToString("E")) ^ Hash(a.ToString("e1")) ^ Hash(a.ToString("G")) ^
               Hash(a.ToString("G0")) ^ Hash(a.ToString("g1")) ^ Hash(a.ToString("G9"));
    }

    public static int FormatChars(int x)
    {
        var dest = new char[x < 0 ? 1 : 32];
        decimal a = 1234.567m;
        if (!a.TryFormat(dest, out int count, "N2", null)) return count - 1;
        int n = count;
        for (int i = 0; i < count; i++) n = unchecked(n * 31 + dest[i]);
        return n;
    }

    public static int FormatBytes(int x)
    {
        var dest = new byte[x < 0 ? 1 : 32];
        decimal a = -1234.567m;
        if (!a.TryFormat(dest, out int count, "C1", null)) return count - 1;
        int n = count;
        for (int i = 0; i < count; i++) n = unchecked(n * 31 + dest[i]);
        return n;
    }

    public static int Invalid(int x)
    {
        try { return Bits(decimal.Parse(x < 0 ? "12x" : "1e29", NumberStyles.Float)); }
        catch (FormatException) { return x; }
        catch (OverflowException) { return ~x; }
    }

    public static int InvalidStyle(int x)
    {
        try { return decimal.TryParse("F", NumberStyles.HexNumber, null, out decimal d) ? Bits(d) : 0; }
        catch (ArgumentException) { return x; }
    }

    public static int NullInput(int x)
    {
        try { return Bits(decimal.Parse((string)null)); }
        catch (ArgumentNullException) { return x; }
    }

    public static int FloatInput(int x)
    {
        double d = (double)x / 3.0;
        float f = (float)x / 7.0f;
        return unchecked(Bits(new decimal(d)) + 3 * Bits(new decimal(f)) +
                         5 * Bits((decimal)d) + 7 * Bits((decimal)f));
    }

    public static int FloatBounds(int x)
    {
        double d = x < 0 ? double.NaN : double.PositiveInfinity;
        try { return Bits(new decimal(d)); }
        catch (OverflowException) { return Bits(new decimal(1e-30)); }
    }

    public static int BadFormat(int x)
    {
        decimal a = x;
        try { return a.ToString("X").Length; }
        catch (FormatException) { return x; }
    }
}
