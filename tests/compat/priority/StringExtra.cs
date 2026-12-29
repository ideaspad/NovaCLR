#nullable disable
using System;
using System.Globalization;
using System.Text;

public static class StringExtraCases
{
    static int Hash(string value)
    {
        int result = value.Length;
        for (int i = 0; i < value.Length; i++) result = unchecked(result * 31 + value[i]);
        return result;
    }

    public static int CompareText(int x)
    {
        string a = x < 0 ? "Ab-Z" : x == 0 ? null : "Alpha";
        string b = x < 0 ? "aa-a" : "alpha";
        return string.Compare(a, b) + 3 * string.Compare(a, b, true)
             + 7 * string.Compare(a, b, false, CultureInfo.InvariantCulture)
             + 13 * string.Compare(a, b, CultureInfo.InvariantCulture, CompareOptions.IgnoreCase);
    }

    public static int CompareRange(int x)
    {
        string a = x < 0 ? "_Az" : ":Ab-";
        string b = x < 0 ? "zaa" : "zab_";
        return string.Compare(a, 1, b, 1, 2) + 3 * string.Compare(a, 1, b, 1, 2, true)
             + 7 * string.Compare(a, 1, b, 1, 5, false, CultureInfo.InvariantCulture)
             + 13 * string.Compare(a, 1, b, 1, 2, null, CompareOptions.IgnoreCase);
    }

    public static int CompareInstance(int x)
    {
        string other = x == 0 ? null : x < 0 ? "abc" : "ABC";
        return "aBc".CompareTo(other) + 11 * "aBc".CompareTo((object)other);
    }

    public static int ComparerCulture(int x)
    {
        string other = x < 0 ? "XyZ" : "_";
        return StringComparer.InvariantCulture.Compare("xyz", other)
             + (StringComparer.InvariantCultureIgnoreCase.Equals("xyz", other) ? 7 : 0);
    }

    public static int Search(int x)
    {
        string source = "axAxaXax";
        string part = x < 0 ? "ax" : x == 0 ? "" : "xa";
        return source.IndexOf(part) + 7 * source.IndexOf(part, 2) + 13 * source.IndexOf(part, 1, 4)
             + 31 * source.LastIndexOf(part) + 71 * source.LastIndexOf(part, 5)
             + 137 * source.LastIndexOf(part, 7, 4);
    }

    public static int PrefixSuffix(int x)
    {
        string value = x < 0 ? "aB-CD" : "Ab-cd";
        return (value.StartsWith("aB") ? 1 : 0)
             | (value.EndsWith("cd") ? 2 : 0)
             | (value.StartsWith("ab", true, CultureInfo.InvariantCulture) ? 4 : 0)
             | (value.EndsWith("CD", x != 0, null) ? 8 : 0);
    }

    public static int ReplaceCulture(int x)
    {
        string next = x < 0 ? "QQ" : x == 0 ? null : "a";
        return Hash("Aa-a-A".Replace("a", next, x != 0, CultureInfo.InvariantCulture));
    }

    public static int ChangeCase(int x)
    {
        string value = x < 0 ? "Δe\U00010428" : "ABÉz";
        var culture = CultureInfo.InvariantCulture;
        return unchecked(Hash(value.ToLower()) + 3 * Hash(value.ToUpper())
             + 7 * Hash(value.ToLower(culture)) + 19 * Hash(value.ToUpper(CultureInfo.CurrentCulture)));
    }

    public static int NormalizeAscii(int x)
    {
        string value = x < 0 ? "Aa\0BC" : "a-b-123";
        var form = x < 0 ? NormalizationForm.FormD : NormalizationForm.FormKC;
        return (value.IsNormalized() ? 1 : 0) | (value.IsNormalized(form) ? 2 : 0)
             | (object.ReferenceEquals(value.Normalize(), value) ? 4 : 0)
             | (object.ReferenceEquals(value.Normalize(form), value) ? 8 : 0);
    }

    public static int RejectObject(int x)
    {
        try { return "a".CompareTo((object)x); }
        catch (ArgumentException) { return x ^ 23; }
    }

    public static int RejectRange(int x)
    {
        try { return string.Compare(null, 0, "a", 0, 2, false); }
        catch (ArgumentOutOfRangeException) { return x ^ 51; }
    }

    public static int RejectForm(int x)
    {
        try { return "abc".Normalize((NormalizationForm)(x | 16)).Length; }
        catch (ArgumentException) { return x ^ 67; }
    }

    public static int RejectNullNeedle(int x)
    {
        try { return "abc".IndexOf((string)null, -1, -1); }
        catch (ArgumentNullException) { return x ^ 71; }
    }
}
