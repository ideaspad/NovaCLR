using System;
using System.Globalization;
using System.Text;

public static class Text27Cases
{
    private static string Cluster(int x) =>
        x == 0 ? "A\u0301z" : x == 1 ? "\U0001F469\u200D\U0001F4BB!" :
        x == -1 ? "\U0001F1E8\U0001F1F3\U0001F1EA" : x < 0 ? "\r\nx" : "\u1100\u1161\u11A8q";

    public static int Grapheme(int x)
    {
        string value = Cluster(x);
        string first = StringInfo.GetNextTextElement(value);
        return first.Length + first[0] * 7 + StringInfo.GetNextTextElementLength(value) * 17 +
               StringInfo.GetNextTextElementLength(value.AsSpan()) * 31;
    }

    public static int Offset(int x)
    {
        string value = "K" + Cluster(x);
        int width = StringInfo.GetNextTextElementLength(value, 1);
        string first = StringInfo.GetNextTextElement(value, 1);
        string second = StringInfo.GetNextTextElement(value, width + 1);
        return width + 3 * first.Length + 5 * second.Length + second[0];
    }

    public static int ClusterEdges(int x)
    {
        string s = x == 0 ? "" : x == 1 ? "\u0600a\u0301b" : x == -1 ? "\ud800\u0301!" :
                   x < 0 ? "\u0000\u0301" : "\U0001F600\uFE0F\u200D\U0001F600";
        return StringInfo.GetNextTextElementLength(s) + 7 * StringInfo.GetNextTextElement(s, s.Length).Length +
               11 * StringInfo.GetNextTextElementLength(s, s.Length);
    }

    public static int InvalidOffset(int x)
    {
        int result = 0;
        try { result += StringInfo.GetNextTextElementLength(null); }
        catch (ArgumentNullException) { result += 3; }
        try { result += StringInfo.GetNextTextElement("a", x < 0 ? -1 : 2).Length; }
        catch (ArgumentOutOfRangeException) { result += 11; }
        return result;
    }

    public static int InvariantLookup(int x)
    {
        CultureInfo c = CultureInfo.GetCultureInfo("");
        return c.LCID + CultureInfo.GetCultureInfo(127).Name.Length +
               CultureInfo.GetCultureInfo("", x < 0).KeyboardLayoutId +
               CultureInfo.GetCultureInfo("", "").CompareInfo.LCID +
               CultureInfo.GetCultureInfoByIetfLanguageTag("").LCID +
               (CultureInfo.ReadOnly(c) == c ? 5 : 7) +
               (c.Parent == CultureInfo.InvariantCulture ? 11 : 13);
    }

    public static int CompareSpans(int x)
    {
        var info = CultureInfo.InvariantCulture.CompareInfo;
        string s = x < 0 ? "AbC" : "abc";
        const CompareOptions opt = CompareOptions.OrdinalIgnoreCase;
        return info.Compare(s.AsSpan(), "ABC".AsSpan(), opt) +
               (info.GetHashCode(s.AsSpan(), opt) == info.GetHashCode("abc", opt) ? 5 : 7) +
               (info.IsPrefix(s.AsSpan(), "ab".AsSpan(), opt) ? 11 : 13) +
               (info.IsSuffix(s.AsSpan(), "bc".AsSpan(), opt) ? 17 : 19);
    }

    public static int SearchSpans(int x)
    {
        var info = CultureInfo.InvariantCulture.CompareInfo;
        string s = x == 0 ? "" : x > 0 ? "abABx" : "bAba";
        const CompareOptions opt = CompareOptions.OrdinalIgnoreCase;
        return info.IndexOf(s.AsSpan(), "ab".AsSpan(), opt) +
               7 * info.LastIndexOf(s.AsSpan(), "ab".AsSpan(), opt) +
               11 * info.IndexOf(s.AsSpan(), new Rune('A'), opt) +
               17 * info.LastIndexOf(s.AsSpan(), new Rune('A'), opt);
    }

    public static int MatchWidths(int x)
    {
        var info = CultureInfo.InvariantCulture.CompareInfo;
        string s = x == 0 ? "" : x > 0 ? "abAB" : "bAba";
        const CompareOptions opt = CompareOptions.OrdinalIgnoreCase;
        int first = info.IndexOf(s.AsSpan(), "ab".AsSpan(), opt, out int a);
        int last = info.LastIndexOf(s.AsSpan(), "ab".AsSpan(), opt, out int b);
        bool prefix = info.IsPrefix(s.AsSpan(), "ab".AsSpan(), opt, out int c);
        bool suffix = info.IsSuffix(s.AsSpan(), "ab".AsSpan(), opt, out int e);
        return first + 3 * last + a * 7 + b * 11 + c * 17 + e * 23 +
               (prefix ? 31 : 0) + (suffix ? 47 : 0);
    }
}
