#nullable disable
using System;

public static class CharCases
{
    // Each position is probed, including both halves of a pair and unpaired surrogates.
    private static string Input(int x)
    {
        if (x == 0) return "\0\t\r \u0085\u00a0\u2028\u2029\u3000";
        if (x == 1) return "/09:AFGZafgz~\u007f\u0080";
        if (x == -1) return "éßİıΣςЖ中\u0301\uffff";
        if (x < 0) return "\ud800A\udfff\U00010400\U0001f680\udbff";
        return "\u0669\u00bd\u2165\u00a3\u2014\u2605\U0001d7db";
    }

    public static int Ascii(int x)
    {
        string s = Input(x);
        int hash = 0;
        for (int i = 0; i < s.Length; ++i)
        {
            char c = s[i];
            int bits = (char.IsAscii(c) ? 1 : 0)
                | (char.IsAsciiDigit(c) ? 2 : 0)
                | (char.IsAsciiHexDigit(c) ? 4 : 0)
                | (char.IsAsciiHexDigitLower(c) ? 8 : 0)
                | (char.IsAsciiHexDigitUpper(c) ? 16 : 0)
                | (char.IsAsciiLetter(c) ? 32 : 0)
                | (char.IsAsciiLetterLower(c) ? 64 : 0)
                | (char.IsAsciiLetterOrDigit(c) ? 128 : 0)
                | (char.IsAsciiLetterUpper(c) ? 256 : 0)
                | (char.IsBetween(c, 'A', 'Z') ? 512 : 0);
            hash = unchecked(hash * 31 + bits);
        }
        return hash;
    }

    public static int Units(int x)
    {
        string s = Input(x);
        int hash = 0;
        for (int i = 0; i < s.Length; ++i)
        {
            char c = s[i];
            int bits = (char.IsControl(c) ? 1 : 0)
                | (char.IsDigit(c) ? 2 : 0)
                | (char.IsHighSurrogate(c) ? 4 : 0)
                | (char.IsLowSurrogate(c) ? 8 : 0)
                | (char.IsLetter(c) ? 16 : 0)
                | (char.IsLetterOrDigit(c) ? 32 : 0)
                | (char.IsLower(c) ? 64 : 0)
                | (char.IsNumber(c) ? 128 : 0)
                | (char.IsPunctuation(c) ? 256 : 0)
                | (char.IsSeparator(c) ? 512 : 0)
                | (char.IsSurrogate(c) ? 1024 : 0)
                | (char.IsSymbol(c) ? 2048 : 0)
                | (char.IsUpper(c) ? 4096 : 0)
                | (char.IsWhiteSpace(c) ? 8192 : 0)
                | ((int)char.GetUnicodeCategory(c) << 14);
            hash = unchecked(hash * 31 + bits);
        }
        return hash;
    }

    public static int Scalars(int x)
    {
        string s = Input(x);
        int hash = 0;
        for (int i = 0; i < s.Length; ++i)
        {
            int bits = (char.IsControl(s, i) ? 1 : 0)
                | (char.IsDigit(s, i) ? 2 : 0)
                | (char.IsHighSurrogate(s, i) ? 4 : 0)
                | (char.IsLowSurrogate(s, i) ? 8 : 0)
                | (char.IsLetter(s, i) ? 16 : 0)
                | (char.IsLetterOrDigit(s, i) ? 32 : 0)
                | (char.IsLower(s, i) ? 64 : 0)
                | (char.IsNumber(s, i) ? 128 : 0)
                | (char.IsPunctuation(s, i) ? 256 : 0)
                | (char.IsSeparator(s, i) ? 512 : 0)
                | (char.IsSurrogate(s, i) ? 1024 : 0)
                | (char.IsSymbol(s, i) ? 2048 : 0)
                | (char.IsUpper(s, i) ? 4096 : 0)
                | (char.IsWhiteSpace(s, i) ? 8192 : 0)
                | ((int)char.GetUnicodeCategory(s, i) << 14);
            hash = unchecked(hash * 31 + bits);
        }
        return hash;
    }

    public static int Numeric(int x)
    {
        string s = Input(x);
        int hash = 0;
        for (int i = 0; i < s.Length; ++i)
        {
            hash = unchecked(hash * 31 + (int)(2 * char.GetNumericValue(s[i])));
            hash = unchecked(hash * 31 + (int)(2 * char.GetNumericValue(s, i)));
        }
        return hash;
    }

    public static int InvariantCase(int x)
    {
        string s = Input(x);
        int hash = 0;
        for (int i = 0; i < s.Length; ++i)
        {
            char c = char.Parse(char.ToString(s[i]));
            hash = unchecked(hash * 31 + char.ToLowerInvariant(c));
            hash = unchecked(hash * 31 + char.ToUpperInvariant(c));
        }
        return hash;
    }

    public static int RoundTrip(int x)
    {
        int value = x == 0 ? 0 : x == 1 ? 0xffff : x == -1 ? 0x10000 : x < 0 ? 0x1f680 : 0x10ffff;
        string s = char.ConvertFromUtf32(value);
        if (char.IsSurrogatePair(s, 0))
        {
            if (!char.IsSurrogatePair(s[0], s[1])) return -1;
            if (char.ConvertToUtf32(s[0], s[1]) != value) return -2;
        }
        return char.ConvertToUtf32(s, 0);
    }

    public static int ParseInvalid(int x)
    {
        try { return char.Parse(x == 0 ? null : x == 1 ? "" : Input(x)); }
        catch (ArgumentNullException) { return 71; }
        catch (FormatException) { return 72; }
    }

    public static int IndexInvalid(int x)
    {
        try { return char.IsLetter(x == 0 ? null : "a", x) ? 1 : 0; }
        catch (ArgumentNullException) { return 73; }
        catch (ArgumentOutOfRangeException) { return 74; }
    }

    public static int ScalarInvalid(int x)
    {
        try { return char.ConvertFromUtf32(x == 0 ? 0xd800 : x == 1 ? 0xdfff : x).Length; }
        catch (ArgumentOutOfRangeException) { return 75; }
    }

    public static int PairInvalid(int x)
    {
        try { return char.ConvertToUtf32(x < 0 ? 'a' : '\ud800', x < 0 ? '\udc00' : 'z'); }
        catch (ArgumentOutOfRangeException) { return 76; }
    }

    public static int TextInvalid(int x)
    {
        try { return char.ConvertToUtf32(x == 0 ? "\ud800" : "\U00010000", x); }
        catch (ArgumentOutOfRangeException) { return 77; }
        catch (ArgumentException) { return 78; }
    }
}
