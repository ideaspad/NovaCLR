#nullable disable
using System;

public static class ComparerCases
{
    private static StringComparer Pick(int x) => x < 0 ? StringComparer.OrdinalIgnoreCase : StringComparer.Ordinal;

    public static int CompareStrings(int x)
    {
        var comparer = Pick(x);
        string a = x == 0 ? null : "A\0δ";
        string b = "a\0Δ";
        return comparer.Compare(a, b) + 7 * comparer.Compare(b, a)
             + (comparer.Equals(a, b) ? 131 : 0) + (comparer.Equals(null, null) ? 257 : 0);
    }

    public static int CompareObjects(int x)
    {
        var comparer = Pick(x);
        object a = "Ω";
        object b = "ω";
        object c = x;
        object d = 0;
        return comparer.Compare(a, b) + (comparer.Equals(a, b) ? 13 : 0)
             + 37 * comparer.Compare(c, d) + (comparer.Equals(c, d) ? 103 : 0);
    }

    public static int Recognize(int x)
    {
        StringComparer comparer = x < 0 ? StringComparer.OrdinalIgnoreCase : StringComparer.Ordinal;
        bool known = StringComparer.IsWellKnownOrdinalComparer(comparer, out bool fold);
        bool absent = StringComparer.IsWellKnownOrdinalComparer(null, out bool ignored);
        return (known ? 1 : 0) | (fold ? 2 : 0) | (absent ? 4 : 0) | (ignored ? 8 : 0);
    }

    public static int CultureKinds(int x)
    {
        string text = x < 0 ? "abc" : "abc!";
        return (StringComparer.IsWellKnownOrdinalComparer(StringComparer.CurrentCulture, out _) ? 1 : 0)
             | (StringComparer.IsWellKnownOrdinalComparer(StringComparer.CurrentCultureIgnoreCase, out _) ? 2 : 0)
             | (StringComparer.IsWellKnownOrdinalComparer(StringComparer.InvariantCulture, out _) ? 4 : 0)
             | (StringComparer.IsWellKnownOrdinalComparer(StringComparer.InvariantCultureIgnoreCase, out _) ? 8 : 0)
             | (StringComparer.CurrentCulture.Compare(null, text) < 0 ? 16 : 0)
             | (StringComparer.InvariantCulture.Compare(text, null) > 0 ? 32 : 0);
    }

    public static int Factory(int x)
    {
        var comparison = x < 0 ? StringComparison.OrdinalIgnoreCase : StringComparison.Ordinal;
        var first = StringComparer.FromComparison(comparison);
        var second = Pick(x);
        return (first == second ? 1 : 0)
             | (first.Equals("\U00010400", "\U00010428") ? 2 : 0)
             | (StringComparer.CurrentCulture == StringComparer.CurrentCulture ? 4 : 0)
             | (StringComparer.InvariantCulture == StringComparer.InvariantCulture ? 8 : 0);
    }

    public static int HashAgreement(int x)
    {
        string text = x == 0 ? "" : x < 0 ? "ab\0Ω\U00010428" : "Σa\ud800";
        string copy = new string(text.ToCharArray());
        var comparer = Pick(x);
        var comparison = x < 0 ? StringComparison.OrdinalIgnoreCase : StringComparison.Ordinal;
        ReadOnlySpan<char> span = copy;
        int hash = comparer.GetHashCode(text);
        return (hash == comparer.GetHashCode((object)copy) ? 1 : 0)
             | (hash == string.GetHashCode(span, comparison) ? 2 : 0)
             | (hash == text.GetHashCode(comparison) ? 4 : 0)
             | (text.GetHashCode() == string.GetHashCode(span) ? 8 : 0)
             | (StringComparer.Ordinal.GetHashCode(copy) == text.GetHashCode() ? 16 : 0);
    }

    public static int FoldedHash(int x)
    {
        string a = x < 0 ? "aδ\U00010428" : "σbc\0";
        string b = x < 0 ? "AΔ\U00010400" : "ΣBC\0";
        var comparer = StringComparer.OrdinalIgnoreCase;
        return comparer.Equals(a, b) && comparer.GetHashCode(a) == comparer.GetHashCode(b) ? 1 : 0;
    }

    public static int RejectMode(int x)
    {
        try { return StringComparer.FromComparison((StringComparison)(x | 8)).Compare("a", "b"); }
        catch (ArgumentException) { return x ^ 17; }
    }

    public static int RejectNull(int x)
    {
        try { return Pick(x).GetHashCode((string)null); }
        catch (ArgumentNullException) { return x ^ 43; }
    }

    public static int RejectMixed(int x)
    {
        try { return Pick(x).Compare((object)"abc", (object)x); }
        catch (ArgumentException) { return x ^ 67; }
    }
}
