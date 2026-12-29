using System;
using System.Globalization;

public static class Text28Cases
{
    public static int NumberReadOnly(int x) =>
        CultureInfo.InvariantCulture.NumberFormat.IsReadOnly ? x : 17;

    public static int TextReadOnly(int x) =>
        CultureInfo.InvariantCulture.TextInfo.IsReadOnly ? x : 23;

    public static int Provider(int x)
    {
        var culture = x < 0 ? CultureInfo.GetCultureInfo("") : CultureInfo.InvariantCulture;
        var n = culture.NumberFormat;
        return (NumberFormatInfo.GetInstance(culture) == n ? 1 : 0) +
            (NumberFormatInfo.ReadOnly(n) == n ? 2 : 0) +
            (NumberFormatInfo.CurrentInfo == n ? 4 : 0) +
            (NumberFormatInfo.InvariantInfo == n ? 8 : 0) +
            (NumberFormatInfo.GetInstance(null) == NumberFormatInfo.InvariantInfo ? 16 : 0);
    }

    public static int Currency(int x)
    {
        var n = NumberFormatInfo.InvariantInfo;
        return n.CurrencyDecimalDigits + 7 * n.CurrencyDecimalSeparator[0] +
            11 * n.CurrencyGroupSeparator[0] + n.CurrencyNegativePattern * 31 +
            n.CurrencyPositivePattern * 61 + n.CurrencySymbol[0] + x;
    }

    public static int Number(int x)
    {
        var n = NumberFormatInfo.CurrentInfo;
        return n.NumberDecimalDigits + 7 * n.NumberDecimalSeparator[0] + 11 * n.NumberGroupSeparator[0] +
            n.NumberNegativePattern * 17 + n.NegativeSign[0] * 23 + n.PositiveSign[0] * 53 +
            (int)n.DigitSubstitution + x;
    }

    public static int Percent(int x)
    {
        var n = CultureInfo.InvariantCulture.NumberFormat;
        return n.PercentDecimalDigits + 3 * n.PercentDecimalSeparator[0] + 7 * n.PercentGroupSeparator[0] +
            n.PercentNegativePattern * 13 + n.PercentPositivePattern * 23 +
            n.PercentSymbol[0] + n.PerMilleSymbol[0] * 11 + x;
    }

    public static int Special(int x)
    {
        var n = CultureInfo.InvariantCulture.NumberFormat;
        string s = x < 0 ? n.NegativeInfinitySymbol : x > 0 ? n.PositiveInfinitySymbol : n.NaNSymbol;
        return s.Length * 13 + s[0] + s[s.Length - 1] * 7 + (s == "NaN" ? 13 : 0);
    }

    public static int Arrays(int x)
    {
        var n = NumberFormatInfo.InvariantInfo;
        int[] group = n.CurrencyGroupSizes;
        group[0] = x;
        int result = n.NumberGroupSizes[0] + n.CurrencyGroupSizes[0] * 11 +
                     n.PercentGroupSizes[0] * 17 + group[0];
        string[] digits = n.NativeDigits;
        digits[0] = "changed";
        string[] next = n.NativeDigits;
        return result + next[0][0] * 5 + next[next.Length - 1][0] + digits[0].Length;
    }

    public static int Pages(int x)
    {
        var t = CultureInfo.InvariantCulture.TextInfo;
        return t.LCID + t.ANSICodePage * 3 + t.OEMCodePage * 7 +
            t.MacCodePage * 11 + t.EBCDICCodePage * 13 + x;
    }

    public static int Text(int x)
    {
        var t = CultureInfo.GetCultureInfo("").TextInfo;
        return t.CultureName.Length + (t.IsRightToLeft ? 7 : 0) +
            (TextInfo.ReadOnly(t) == t ? 11 : 0) + t.ListSeparator[0] + x;
    }

    public static int CaseMap(int x)
    {
        var t = CultureInfo.InvariantCulture.TextInfo;
        string s = x == 0 ? "text" : x == 1 ? "\u03A9b" : x == -1 ? "A\u00e9" : x < 0 ? "\ud800" : "\U00010428";
        return t.ToLower(s[0]) + 3 * t.ToUpper(s[0]) +
            (t.ToLower(s) == s.ToLowerInvariant() ? 11 : 0) +
            (t.ToUpper(s) == s.ToUpperInvariant() ? 23 : 0);
    }

    public static int NullInfo(int x)
    {
        int result = x;
        try { result += NumberFormatInfo.ReadOnly(null).NumberDecimalDigits; }
        catch (ArgumentNullException) { result += 11; }
        try { result += TextInfo.ReadOnly(null).LCID; }
        catch (ArgumentNullException) { result += 17; }
        try { result += CultureInfo.InvariantCulture.TextInfo.ToLower((string)null).Length; }
        catch (ArgumentNullException) { result += 23; }
        return result;
    }

    public static int ProviderSelf(int x)
    {
        var n = x < 0 ? CultureInfo.GetCultureInfo("").NumberFormat : NumberFormatInfo.InvariantInfo;
        return NumberFormatInfo.GetInstance(n) == n ? x + 9 : x + 7;
    }

    public static int NullNames(int x)
    {
        int value = x;
        try { value += StringInfo.ParseCombiningCharacters(null).Length; }
        catch (ArgumentNullException e) { if (e.ParamName == "str") value += 1; }
        try { value += NumberFormatInfo.ReadOnly(null).NumberDecimalDigits; }
        catch (ArgumentNullException e) { if (e.ParamName == "nfi") value += 2; }
        try { value += TextInfo.ReadOnly(null).LCID; }
        catch (ArgumentNullException e) { if (e.ParamName == "textInfo") value += 4; }
        try { value += CultureInfo.InvariantCulture.TextInfo.ToUpper((string)null).Length; }
        catch (ArgumentNullException e) { if (e.ParamName == "str") value += 8; }
        try { value += StringInfo.GetNextTextElementLength((string)null); }
        catch (ArgumentNullException e) { if (e.ParamName == "str") value += 16; }
        try { value += CultureInfo.ReadOnly(null).LCID; }
        catch (ArgumentNullException e) { if (e.ParamName == "ci") value += 32; }
        return value;
    }

    public static int ClusterStarts(int x)
    {
        string s = x == 0 ? "" : x == 1 ? "A\u0301b\r\n" : x == -1 ? "a\U0001F1EA\U0001F1FAz" :
            x < 0 ? "\u1100\u1161\u11A8a" : "\U0001F469\u200D\U0001F4BBx";
        int[] indices = StringInfo.ParseCombiningCharacters(s);
        int hash = indices.Length;
        for (int i = 0; i < indices.Length; ++i)
            hash = hash * 31 + indices[i] + StringInfo.GetNextTextElementLength(s, indices[i]) * 5;
        return hash;
    }
}
