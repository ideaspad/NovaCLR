using System;
using System.Text;

public static class Text29Cases
{
    private static string Input(int x) =>
        x == 0 ? "e\u0301\u0323" : x == 1 ? "\u00c5\u212b\uFB03" :
        x == -1 ? "\u1100\u1161\u11a8\uac01" : x < 0 ? "\U0001d15e\U0001d400" :
        "\u0301\u0316\u0300\u03b1\u0313\u0301\u0345";

    private static int Digest(string value)
    {
        int hash = 17;
        for (int i = 0; i < value.Length; ++i) hash = unchecked(31 * hash + value[i]);
        return hash;
    }

    public static int Canonical(int x)
    {
        string s = Input(x);
        string c = s.Normalize();
        string d = s.Normalize(NormalizationForm.FormD);
        return Digest(c) ^ Digest(d) * 7 ^ (s.IsNormalized() ? 4 : 0) ^
            (s.IsNormalized(NormalizationForm.FormD) ? 8 : 0);
    }

    public static int Extensions(int x)
    {
        string s = Input(x);
        string c = StringNormalizationExtensions.Normalize(s);
        string k = StringNormalizationExtensions.Normalize(s, NormalizationForm.FormKC);
        return Digest(c) ^ Digest(k) * 7 ^
            (StringNormalizationExtensions.IsNormalized(s) ? 4 : 0) ^
            (StringNormalizationExtensions.IsNormalized(s, NormalizationForm.FormKD) ? 8 : 0);
    }

    public static int SpanInfo(int x)
    {
        ReadOnlySpan<char> s = Input(x).AsSpan();
        return s.GetNormalizedLength(NormalizationForm.FormKD) * 11 +
            s.GetNormalizedLength(NormalizationForm.FormC) * 17 +
            (s.IsNormalized(NormalizationForm.FormKC) ? 1 : 0);
    }

    public static int Destination(int x)
    {
        ReadOnlySpan<char> source = Input(x).AsSpan();
        char[] result = new char[16];
        result[0] = '?';
        result[15] = '!';
        bool ok = source.TryNormalize(result.AsSpan(1, 14), out int count, NormalizationForm.FormKD);
        return (ok ? 7 : 11) + count * 13 + Digest(new string(result));
    }

    public static int ShortDestination(int x)
    {
        ReadOnlySpan<char> source = Input(x).AsSpan();
        bool ok = source.TryNormalize(Span<char>.Empty, out int count, NormalizationForm.FormKD);
        return (ok ? 7 : 11) + count * 13;
    }

    public static int Malformed(int x)
    {
        string s = x == 0 ? "\udc00" : x == 1 ? "\ud810" :
            x == -1 ? "\uffff" : x < 0 ? "\ud800A" : "\ud800\ud800";
        int caught = 0;
        try { caught += s.Normalize().Length; }
        catch (ArgumentException) { caught = 17; }
        try { caught += s.AsSpan().GetNormalizedLength(NormalizationForm.FormC); }
        catch (ArgumentException) { caught += 11; }
        return caught;
    }
}

