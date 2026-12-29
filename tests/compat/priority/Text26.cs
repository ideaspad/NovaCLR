using System;
using System.Globalization;

public static class Text26Cases
{
    private static string Key(int x) => x == 0 ? "a" : x == 1 ? "B" : x == -1 ? "ba" : x < 0 ? "" : "AB";

    private static int Options(int x) => (int)(
        x == 0 ? CompareOptions.None : x == 1 ? CompareOptions.Ordinal :
        x < 0 ? CompareOptions.OrdinalIgnoreCase : CompareOptions.IgnoreCase);

    public static int Identity(int x)
    {
        var c = CultureInfo.InvariantCulture;
        return c.LCID + c.KeyboardLayoutId * 3 + (int)c.CultureTypes * 17 +
               (c.IsReadOnly ? 11 : 0) + (c.IsNeutralCulture ? 23 : 0) +
               (c.UseUserOverride ? 31 : 0) + (c.Parent == c ? 41 : 0) + x;
    }

    public static int Names(int x)
    {
        var c = CultureInfo.InvariantCulture;
        return c.Name.Length + c.IetfLanguageTag.Length + c.NativeName.Length * 3 +
               (c.EnglishName == c.DisplayName ? 7 : 0) + c.ThreeLetterISOLanguageName[2] +
               c.ThreeLetterWindowsLanguageName[0] + c.TwoLetterISOLanguageName[1] + x;
    }

    public static int Lookup(int x)
    {
        var info = CultureInfo.InvariantCulture.CompareInfo;
        return info.Name.Length + info.LCID + CompareInfo.GetCompareInfo("").LCID +
               CompareInfo.GetCompareInfo(127).Compare(Key(x), "a");
    }

    public static int Compare(int x)
    {
        var c = CultureInfo.InvariantCulture.CompareInfo;
        string key = Key(x);
        var options = (CompareOptions)Options(x);
        return c.Compare(key, "ab") + 3 * c.Compare(key, "ab", options) +
               7 * c.Compare(key, 0, "aBc", 1) + 13 * c.Compare("k" + key, 1, "zA", 1, options) +
               19 * c.Compare("aa", 1, 1, key, 0, key.Length) +
               31 * c.Compare("aB", 0, 1, key, 0, key.Length, options);
    }

    public static int PrefixSuffix(int x)
    {
        var c = CultureInfo.InvariantCulture.CompareInfo;
        string key = Key(x);
        return (c.IsPrefix("aBaB", key) ? 1 : 0) + (c.IsSuffix("aBaB", key) ? 2 : 0) +
               (c.IsPrefix("aBaB", key, (CompareOptions)Options(x)) ? 4 : 0) + (c.IsSuffix("aBaB", key, (CompareOptions)Options(x)) ? 8 : 0);
    }

    public static int Find(int x)
    {
        var c = CultureInfo.InvariantCulture.CompareInfo;
        const string s = "baBAab";
        string k = Key(x);
        var opt = (CompareOptions)Options(x);
        return c.IndexOf(s, k) + c.IndexOf(s, k, 1) * 3 + c.IndexOf(s, k, 2, 3) * 5 +
               c.IndexOf(s, k, opt) * 7 + c.IndexOf(s, k, 1, opt) * 11 + c.IndexOf(s, k, 2, 3, opt) * 17;
    }

    public static int FindLast(int x)
    {
        var c = CultureInfo.InvariantCulture.CompareInfo;
        const string s = "baBAab";
        string k = Key(x);
        var opt = (CompareOptions)Options(x);
        return c.LastIndexOf(s, k) + c.LastIndexOf(s, k, 4) * 3 + c.LastIndexOf(s, k, 5, 3) * 5 +
               c.LastIndexOf(s, k, opt) * 7 + c.LastIndexOf(s, k, 4, opt) * 11 +
               c.LastIndexOf(s, k, 5, 3, opt) * 17;
    }

    public static int FindChar(int x)
    {
        var c = CultureInfo.InvariantCulture.CompareInfo;
        const string s = "baBAab";
        char k = x < 0 ? 'B' : 'a';
        var opt = (CompareOptions)Options(x);
        return c.IndexOf(s, k) + c.IndexOf(s, k, 1) * 3 + c.IndexOf(s, k, 2, 3) * 5 +
               c.IndexOf(s, k, opt) * 7 + c.IndexOf(s, k, 1, opt) * 11 + c.IndexOf(s, k, 2, 3, opt) * 17;
    }

    public static int FindLastChar(int x)
    {
        var c = CultureInfo.InvariantCulture.CompareInfo;
        const string s = "baBAab";
        char k = x < 0 ? 'B' : 'a';
        var opt = (CompareOptions)Options(x);
        return c.LastIndexOf(s, k) + c.LastIndexOf(s, k, 4) * 3 + c.LastIndexOf(s, k, 5, 3) * 5 +
               c.LastIndexOf(s, k, opt) * 7 + c.LastIndexOf(s, k, 4, opt) * 11 +
               c.LastIndexOf(s, k, 5, 3, opt) * 17;
    }

    public static int HashPair(int x)
    {
        var c = CultureInfo.InvariantCulture.CompareInfo;
        string s = x > 0 ? "A" : "B";
        return c.GetHashCode(s, CompareOptions.OrdinalIgnoreCase) ==
               c.GetHashCode(s.ToLowerInvariant(), CompareOptions.OrdinalIgnoreCase) ? x : 7;
    }

    public static int Errors(int x)
    {
        var c = CultureInfo.InvariantCulture.CompareInfo;
        int result = 0;
        try { result += c.Compare("a", 0, 2, "", 0, 0); }
        catch (ArgumentOutOfRangeException) { result += 3; }
        try { result += c.LastIndexOf("abc", "c", 1, 3); }
        catch (ArgumentOutOfRangeException) { result += 5; }
        try { result += c.IndexOf(null, "abc"); }
        catch (ArgumentNullException) { result += 7; }
        try { result += c.IndexOf("abc", "ab", (CompareOptions)(-1)); }
        catch (ArgumentException) { result += 11; }
        return result + c.Compare(x < 0 ? null : "", null);
    }

    public static int UnicodeOrdinal(int x)
    {
        var c = CultureInfo.InvariantCulture.CompareInfo;
        const string s = "\u03A9\U0001F600\u03C9";
        return c.LastIndexOf(s, '\u03A9', CompareOptions.OrdinalIgnoreCase) * 3 +
               c.IndexOf(s, "\U0001F600", CompareOptions.Ordinal) +
               (c.IsPrefix(s, x > 0 ? "\u03C9" : "\u03A9", CompareOptions.OrdinalIgnoreCase) ? 9 : 0);
    }
}
