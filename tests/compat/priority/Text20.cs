#nullable disable
using System;
using System.Globalization;
using System.Text;
using System.Text.Unicode;

public static class Text20Cases
{
    private static int Hash(byte[] data)
    {
        int h = 0;
        for (int i = 0; i < data.Length; ++i) h = unchecked(h * 31 + data[i]);
        return h;
    }

    private static int Units(char[] data)
    {
        int h = 0;
        for (int i = 0; i < data.Length; ++i) h = unchecked(h * 37 + data[i]);
        return h;
    }

    private static byte[] Input(int x)
    {
        var data = new byte[5];
        data[0] = 32;
        data[1] = 65;
        data[2] = (byte)x;
        data[3] = 122;
        data[4] = 9;
        return data;
    }

    public static int Info(int x)
    {
        string text = "\u00B2\u2161\u00BD\u0665\u2468\U0001D7D9\U0001F10A\uD800";
        int h = (int)CharUnicodeInfo.GetUnicodeCategory(x & 0xffff);
        for (int i = 0; i < text.Length; ++i)
        {
            char c = text[i];
            h = unchecked(h * 31 + CharUnicodeInfo.GetDecimalDigitValue(c));
            h = unchecked(h * 31 + CharUnicodeInfo.GetDigitValue(c));
            h = unchecked(h * 31 + (int)(CharUnicodeInfo.GetNumericValue(c) * 10));
            h = unchecked(h * 31 + (int)CharUnicodeInfo.GetUnicodeCategory(c));
            h = unchecked(h * 31 + CharUnicodeInfo.GetDecimalDigitValue(text, i));
            h = unchecked(h * 31 + CharUnicodeInfo.GetDigitValue(text, i));
            h = unchecked(h * 31 + (int)(CharUnicodeInfo.GetNumericValue(text, i) * 10));
            h = unchecked(h * 31 + (int)CharUnicodeInfo.GetUnicodeCategory(text, i));
        }
        return h ^ (int)CharUnicodeInfo.GetUnicodeCategory(0x1F680);
    }

    public static int InfoErrors(int x)
    {
        int h = x;
        try { h += (int)CharUnicodeInfo.GetUnicodeCategory(0x110000); }
        catch (ArgumentOutOfRangeException) { h ^= 1; }
        try { h += CharUnicodeInfo.GetDigitValue("7", -1); }
        catch (ArgumentOutOfRangeException) { h ^= 2; }
        try { h += CharUnicodeInfo.GetDecimalDigitValue(null, 0); }
        catch (ArgumentNullException) { h ^= 4; }
        try { h += (int)CharUnicodeInfo.GetNumericValue("", 0); }
        catch (ArgumentOutOfRangeException) { h ^= 8; }
        return h;
    }

    public static int Compare(int x)
    {
        ReadOnlySpan<byte> b = Input(x);
        ReadOnlySpan<char> c = " A\0z\t";
        int h = Ascii.IsValid((byte)x) ? 1 : 0;
        if (Ascii.IsValid((char)x)) h |= 2;
        if (Ascii.IsValid(b)) h |= 4;
        if (Ascii.IsValid(c)) h |= 8;
        if (Ascii.Equals(b, b)) h |= 16;
        if (Ascii.Equals(c, b)) h |= 32;
        if (Ascii.Equals(b, c)) h |= 64;
        if (Ascii.Equals("é", "é")) h |= 128;
        if (Ascii.EqualsIgnoreCase(b, b)) h |= 256;
        if (Ascii.EqualsIgnoreCase(c, b)) h |= 512;
        if (Ascii.EqualsIgnoreCase(b, " a\0Z\t")) h |= 1024;
        if (Ascii.EqualsIgnoreCase(c, " a\0Z\t")) h |= 2048;
        return h;
    }

    public static int Trimming(int x)
    {
        ReadOnlySpan<byte> bytes = Input(x);
        ReadOnlySpan<char> text = x < 0 ? "\t\v\r\n" : "  \u0085text \t";
        var a = Ascii.Trim(bytes);
        var b = Ascii.TrimStart(bytes);
        var c = Ascii.TrimEnd(bytes);
        var d = Ascii.Trim(text);
        var e = Ascii.TrimStart(text);
        var f = Ascii.TrimEnd(text);
        int h = a.Start.Value * 17 + a.End.Value;
        h = unchecked(h * 31 + b.Start.Value * 17 + b.End.Value);
        h = unchecked(h * 31 + c.Start.Value * 17 + c.End.Value);
        h = unchecked(h * 31 + d.Start.Value * 17 + d.End.Value);
        h = unchecked(h * 31 + e.Start.Value * 17 + e.End.Value);
        return unchecked(h * 31 + f.Start.Value * 17 + f.End.Value);
    }

    public static int Lower(int x)
    {
        ReadOnlySpan<byte> b = Input(x);
        ReadOnlySpan<char> c = "AZaZé";
        var bytes = new byte[8];
        var chars = new char[8];
        int h = (int)Ascii.ToLower(b, bytes, out int n) + n + Hash(bytes);
        h ^= (int)Ascii.ToLower(b, chars, out n) + n + Units(chars);
        h ^= (int)Ascii.ToLower(c, bytes, out n) + n + Hash(bytes);
        h ^= (int)Ascii.ToLower(c, chars, out n) + n + Units(chars);
        h ^= (int)Ascii.ToUpperInPlace(bytes, out n) + n + Hash(bytes);
        return h ^ ((int)Ascii.ToUpperInPlace(chars, out n) + n + Units(chars));
    }

    public static int Upper(int x)
    {
        ReadOnlySpan<byte> b = Input(x);
        ReadOnlySpan<char> c = "ByE!";
        var bytes = new byte[3];
        var chars = new char[8];
        int h = (int)Ascii.ToUpper(b, bytes, out int n) + n + Hash(bytes);
        h ^= (int)Ascii.ToUpper(b, chars, out n) + n + Units(chars);
        h ^= (int)Ascii.ToUpper(c, bytes, out n) + n + Hash(bytes);
        h ^= (int)Ascii.ToUpper(c, chars, out n) + n + Units(chars);
        h ^= (int)Ascii.ToLowerInPlace(bytes, out n) + n + Hash(bytes);
        return h ^ ((int)Ascii.ToLowerInPlace(chars, out n) + n + Units(chars));
    }

    public static int AsciiConversion(int x)
    {
        byte[] data = Input(x);
        var chars = new char[5];
        int h = (int)Ascii.ToUtf16(data, chars, out int n) + n + Units(chars);
        h ^= (int)Ascii.FromUtf16("abcΩ", data, out n) + n + Hash(data);
        try { h += (int)Ascii.ToUpper(data, data, out n); }
        catch (InvalidOperationException) { h ^= 1; }
        return h;
    }

    public static int Encode(int x)
    {
        string text = x < 0 ? "A\uD800" : x == 0 ? "A\uDC00b" : "Aé\u20AC\U0001F680";
        int h = 0;
        for (int mode = 0; mode < 4; ++mode)
        for (int n = 0; n <= 10; ++n)
        {
            var data = new byte[n];
            int status = (int)Utf8.FromUtf16(text, data, out int used, out int written,
                                             (mode & 1) != 0, (mode & 2) != 0);
            h = unchecked(31 * h + status * 7 + used * 13 + written * 17 + Hash(data));
        }
        return h;
    }

    public static int Decode(int x)
    {
        var data = new byte[5];
        data[0] = 65;
        data[1] = 0xF0;
        data[2] = 0x9F;
        data[3] = 0x9A;
        data[4] = x < 0 ? (byte)0x80 : (byte)0xFF;
        ReadOnlySpan<byte> bytes = data;
        var view = bytes.Slice(0, x == 0 ? 4 : 5);
        int h = Utf8.IsValid(view) ? 1 : 0;
        for (int mode = 0; mode < 4; ++mode)
        for (int n = 0; n <= 6; ++n)
        {
            var chars = new char[n];
            int status = (int)Utf8.ToUtf16(view, chars, out int used, out int written,
                                           (mode & 1) != 0, (mode & 2) != 0);
            h = unchecked(31 * h + status * 7 + used * 13 + written * 17 + Units(chars));
        }
        return h;
    }
}
