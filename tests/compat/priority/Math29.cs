using System;

public static class Math29Cases
{
    public static int ParseBoolean(int x)
    {
        string s = x < 0 ? "  FaLsE\0" : "\u2003tRuE ";
        bool a = bool.Parse(s);
        bool b = bool.Parse(s.AsSpan());
        bool ok = bool.TryParse(x == 0 ? null : s, out bool c);
        bool spanOk = bool.TryParse((x == 1 ? "true!" : s).AsSpan(), out bool d);
        return (a ? 1 : 0) + (b ? 2 : 0) + (ok ? 4 : 0) + (c ? 8 : 0)
            + (spanOk ? 16 : 0) + (d ? 32 : 0);
    }

    public static int BoolInstance(int x)
    {
        bool a = x > 0;
        bool b = false;
        int score = a.CompareTo(b) * 7 + a.CompareTo(null) + (a.Equals(b) ? 13 : 0);
        score += a.Equals((object)null) ? 21 : 0;
        score += a.GetHashCode() ^ a.ToString().Length ^ a.ToString((IFormatProvider)null).Length * 17;
        score ^= (int)a.GetTypeCode();
        return score;
    }

    public static int BoolFormat(int x)
    {
        bool a = x > 0;
        Span<char> chars = new char[x == 1 ? 1 : 64];
        return a.TryFormat(chars, out int n) ? chars[0] + n : n;
    }

    public static int SbyteInstance(int x)
    {
        sbyte a = (sbyte)x;
        sbyte b = (sbyte)1;
        int score = a.CompareTo(b) * 7 + a.CompareTo(null) + (a.Equals(b) ? 13 : 0);
        score += a.Equals((object)null) ? 21 : 0;
        score += a.GetHashCode() ^ a.ToString().Length ^ a.ToString((IFormatProvider)null).Length * 17;
        score ^= (int)a.GetTypeCode();
        score ^= a.ToString("X4").Length + a.ToString("X4", null)[0] * 37;
        return score;
    }

    public static int ByteInstance(int x)
    {
        byte a = (byte)x;
        byte b = (byte)1;
        int score = a.CompareTo(b) * 7 + a.CompareTo(null) + (a.Equals(b) ? 13 : 0);
        score += a.Equals((object)null) ? 21 : 0;
        score += a.GetHashCode() ^ a.ToString().Length ^ a.ToString((IFormatProvider)null).Length * 17;
        score ^= (int)a.GetTypeCode();
        score ^= a.ToString("X4").Length + a.ToString("X4", null)[0] * 37;
        return score;
    }

    public static int ShortInstance(int x)
    {
        short a = (short)x;
        short b = (short)1;
        int score = a.CompareTo(b) * 7 + a.CompareTo(null) + (a.Equals(b) ? 13 : 0);
        score += a.Equals((object)null) ? 21 : 0;
        score += a.GetHashCode() ^ a.ToString().Length ^ a.ToString((IFormatProvider)null).Length * 17;
        score ^= (int)a.GetTypeCode();
        score ^= a.ToString("X4").Length + a.ToString("X4", null)[0] * 37;
        return score;
    }

    public static int ShortFormat(int x)
    {
        short a = (short)x;
        Span<char> chars = new char[x == 1 ? 1 : 64];
        Span<byte> bytes = new byte[x == 1 ? 1 : 64];
        ReadOnlySpan<char> spec = "X4".AsSpan();
        int score = a.TryFormat(chars, out int n, spec, null) ? chars[n - 1] + n : n;
        return score + (a.TryFormat(bytes, out int m, spec, null) ? bytes[0] + m : m);
    }

    public static int UshortInstance(int x)
    {
        ushort a = (ushort)x;
        ushort b = (ushort)1;
        int score = a.CompareTo(b) * 7 + a.CompareTo(null) + (a.Equals(b) ? 13 : 0);
        score += a.Equals((object)null) ? 21 : 0;
        score += a.GetHashCode() ^ a.ToString().Length ^ a.ToString((IFormatProvider)null).Length * 17;
        score ^= (int)a.GetTypeCode();
        score ^= a.ToString("X4").Length + a.ToString("X4", null)[0] * 37;
        return score;
    }

    public static int UshortFormat(int x)
    {
        ushort a = (ushort)x;
        Span<char> chars = new char[x == 1 ? 1 : 64];
        Span<byte> bytes = new byte[x == 1 ? 1 : 64];
        ReadOnlySpan<char> spec = "X4".AsSpan();
        int score = a.TryFormat(chars, out int n, spec, null) ? chars[n - 1] + n : n;
        return score + (a.TryFormat(bytes, out int m, spec, null) ? bytes[0] + m : m);
    }

    public static int IntInstance(int x)
    {
        int a = (int)x;
        int b = (int)1;
        int score = a.CompareTo(b) * 7 + a.CompareTo(null) + (a.Equals(b) ? 13 : 0);
        score += a.Equals((object)null) ? 21 : 0;
        score += a.GetHashCode() ^ a.ToString().Length ^ a.ToString((IFormatProvider)null).Length * 17;
        score ^= (int)a.GetTypeCode();
        score ^= a.ToString("X4").Length + a.ToString("X4", null)[0] * 37;
        return score;
    }

    public static int IntFormat(int x)
    {
        int a = (int)x;
        Span<char> chars = new char[x == 1 ? 1 : 64];
        Span<byte> bytes = new byte[x == 1 ? 1 : 64];
        ReadOnlySpan<char> spec = "X4".AsSpan();
        int score = a.TryFormat(chars, out int n, spec, null) ? chars[n - 1] + n : n;
        return score + (a.TryFormat(bytes, out int m, spec, null) ? bytes[0] + m : m);
    }

    public static int UintInstance(int x)
    {
        uint a = (uint)x;
        uint b = (uint)1;
        int score = a.CompareTo(b) * 7 + a.CompareTo(null) + (a.Equals(b) ? 13 : 0);
        score += a.Equals((object)null) ? 21 : 0;
        score += a.GetHashCode() ^ a.ToString().Length ^ a.ToString((IFormatProvider)null).Length * 17;
        score ^= (int)a.GetTypeCode();
        score ^= a.ToString("X4").Length + a.ToString("X4", null)[0] * 37;
        return score;
    }

    public static int UintFormat(int x)
    {
        uint a = (uint)x;
        Span<char> chars = new char[x == 1 ? 1 : 64];
        Span<byte> bytes = new byte[x == 1 ? 1 : 64];
        ReadOnlySpan<char> spec = "X4".AsSpan();
        int score = a.TryFormat(chars, out int n, spec, null) ? chars[n - 1] + n : n;
        return score + (a.TryFormat(bytes, out int m, spec, null) ? bytes[0] + m : m);
    }

    public static int LongInstance(int x)
    {
        long a = (long)x;
        long b = (long)1;
        int score = a.CompareTo(b) * 7 + a.CompareTo(null) + (a.Equals(b) ? 13 : 0);
        score += a.Equals((object)null) ? 21 : 0;
        score += a.GetHashCode() ^ a.ToString().Length ^ a.ToString((IFormatProvider)null).Length * 17;
        score ^= (int)a.GetTypeCode();
        score ^= a.ToString("X4").Length + a.ToString("X4", null)[0] * 37;
        return score;
    }

    public static int LongFormat(int x)
    {
        long a = (long)x;
        Span<char> chars = new char[x == 1 ? 1 : 64];
        Span<byte> bytes = new byte[x == 1 ? 1 : 64];
        ReadOnlySpan<char> spec = "X4".AsSpan();
        int score = a.TryFormat(chars, out int n, spec, null) ? chars[n - 1] + n : n;
        return score + (a.TryFormat(bytes, out int m, spec, null) ? bytes[0] + m : m);
    }

    public static int UlongInstance(int x)
    {
        ulong a = (ulong)x;
        ulong b = (ulong)1;
        int score = a.CompareTo(b) * 7 + a.CompareTo(null) + (a.Equals(b) ? 13 : 0);
        score += a.Equals((object)null) ? 21 : 0;
        score += a.GetHashCode() ^ a.ToString().Length ^ a.ToString((IFormatProvider)null).Length * 17;
        score ^= (int)a.GetTypeCode();
        score ^= a.ToString("X4").Length + a.ToString("X4", null)[0] * 37;
        return score;
    }

    public static int UlongFormat(int x)
    {
        ulong a = (ulong)x;
        Span<char> chars = new char[x == 1 ? 1 : 64];
        Span<byte> bytes = new byte[x == 1 ? 1 : 64];
        ReadOnlySpan<char> spec = "X4".AsSpan();
        int score = a.TryFormat(chars, out int n, spec, null) ? chars[n - 1] + n : n;
        return score + (a.TryFormat(bytes, out int m, spec, null) ? bytes[0] + m : m);
    }

    public static int FloatInstance(int x)
    {
        float a = x == 0 ? float.NaN : (float)x;
        float b = (float)1;
        int score = a.CompareTo(b) * 7 + a.CompareTo(null) + (a.Equals(b) ? 13 : 0);
        score += a.Equals((object)null) ? 21 : 0;
        score += a.GetHashCode() ^ a.ToString().Length ^ a.ToString((IFormatProvider)null).Length * 17;
        score ^= (int)a.GetTypeCode();
        score ^= a.ToString("F2").Length + a.ToString("F2", null)[0] * 37;
        return score;
    }

    public static int FloatFormat(int x)
    {
        float a = x == 0 ? float.NaN : (float)x;
        Span<char> chars = new char[x == 1 ? 1 : 64];
        Span<byte> bytes = new byte[x == 1 ? 1 : 64];
        ReadOnlySpan<char> spec = "F2".AsSpan();
        int score = a.TryFormat(chars, out int n, spec, null) ? chars[n - 1] + n : n;
        return score + (a.TryFormat(bytes, out int m, spec, null) ? bytes[0] + m : m);
    }

    public static int DoubleInstance(int x)
    {
        double a = x == 0 ? double.NaN : (double)x;
        double b = (double)1;
        int score = a.CompareTo(b) * 7 + a.CompareTo(null) + (a.Equals(b) ? 13 : 0);
        score += a.Equals((object)null) ? 21 : 0;
        score += a.GetHashCode() ^ a.ToString().Length ^ a.ToString((IFormatProvider)null).Length * 17;
        score ^= (int)a.GetTypeCode();
        score ^= a.ToString("F2").Length + a.ToString("F2", null)[0] * 37;
        return score;
    }

    public static int DoubleFormat(int x)
    {
        double a = x == 0 ? double.NaN : (double)x;
        Span<char> chars = new char[x == 1 ? 1 : 64];
        Span<byte> bytes = new byte[x == 1 ? 1 : 64];
        ReadOnlySpan<char> spec = "F2".AsSpan();
        int score = a.TryFormat(chars, out int n, spec, null) ? chars[n - 1] + n : n;
        return score + (a.TryFormat(bytes, out int m, spec, null) ? bytes[0] + m : m);
    }

    public static int HalfInstance(int x)
    {
        Half a = x == 0 ? Half.NaN : (Half)x;
        Half b = (Half)1;
        int score = a.CompareTo(b) * 7 + a.CompareTo(null) + (a.Equals(b) ? 13 : 0);
        score += a.Equals((object)null) ? 21 : 0;
        score += a.GetHashCode() ^ a.ToString().Length ^ a.ToString((IFormatProvider)null).Length * 17;
        score ^= a.ToString("F2").Length + a.ToString("F2", null)[0] * 37;
        return score;
    }

    public static int HalfFormat(int x)
    {
        Half a = x == 0 ? Half.NaN : (Half)x;
        Span<char> chars = new char[x == 1 ? 1 : 64];
        Span<byte> bytes = new byte[x == 1 ? 1 : 64];
        ReadOnlySpan<char> spec = "F2".AsSpan();
        int score = a.TryFormat(chars, out int n, spec, null) ? chars[n - 1] + n : n;
        return score + (a.TryFormat(bytes, out int m, spec, null) ? bytes[0] + m : m);
    }

    private enum Count { Zero, One }
    public static int OtherInt(int x)
    {
        int a = x;
        return (a.Equals((object)x) ? 1 : 0) + a.CompareTo((object)x) * 9;
    }
    public static int OtherEnum(int x)
    {
        int a = x;
        return a.Equals((object)(Count)x) ? 1 : 0;
    }
    public static int CompareEnum(int x)
    {
        int a = x;
        try
        {
            return a.CompareTo((object)(Count)x);
        }
        catch (ArgumentException)
        {
            return 9;
        }
    }

    public static int Ieee(int x)
    {
        double a = x == 0 ? double.NaN : -0.0;
        return a.CompareTo(double.NaN) + (a.Equals(double.NaN) ? 5 : 0) + a.GetHashCode();
    }

    public static int ByteFormat(int x)
    {
        byte a = (byte)x;
        Span<char> chars = new char[x == 1 ? 1 : 64];
        Span<byte> bytes = new byte[x == 1 ? 1 : 64];
        ReadOnlySpan<char> spec = "X4".AsSpan();
        int score = a.TryFormat(chars, out int n, spec, null) ? chars[n - 1] + n : n;
        return score + (a.TryFormat(bytes, out int m, spec, null) ? bytes[0] + m : m);
    }

    public static int SbyteFormat(int x)
    {
        sbyte a = (sbyte)x;
        Span<char> chars = new char[x == 1 ? 1 : 64];
        Span<byte> bytes = new byte[x == 1 ? 1 : 64];
        ReadOnlySpan<char> spec = "X4".AsSpan();
        int score = a.TryFormat(chars, out int n, spec, null) ? chars[n - 1] + n : n;
        return score + (a.TryFormat(bytes, out int m, spec, null) ? bytes[0] + m : m);
    }
}
