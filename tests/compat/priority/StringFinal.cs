using System;
using System.Globalization;

public static class StringFinalCases
{
    static int Pack(string text)
    {
        int code = text.Length;
        for (int i = 0; i < text.Length; ++i) code = unchecked(code * 31 + text[i]);
        return code;
    }

    public static int FirstUnit(int x)
    {
        string value = x < 0 ? string.Empty : x == 0 ? "\ud800X" : "\u03a9Z";
        return value.GetPinnableReference();
    }

    public static int NullPin(int x)
    {
        string value = x < 0 ? null : "A";
        try { return value.GetPinnableReference(); }
        catch (NullReferenceException) { return x ^ 17; }
    }

    public static int Identity(int x)
    {
        string value = new string(x < 0 ? 'x' : 'y', x & 3);
        ReadOnlySpan<char> span = value;
        return (ReferenceEquals(value, value.ToString()) ? 128 : 0) + span.Length;
    }

    public static unsafe int Wide(int x)
    {
        int* p = stackalloc int[3];
        p[0] = 0x03a90041;
        p[1] = (x & 1) + 0x00430000;
        p[2] = 0;
        string all = new string((char*)p);
        string range = new string((char*)p, 1, 3);
        p[0] = 0;
        return Pack(all) ^ Pack(range);
    }

    public static unsafe int Bytes(int x)
    {
        int* p = stackalloc int[2];
        p[0] = 0x00434241 | ((x & 1) << 24);
        p[1] = 0;
        string all = new string((sbyte*)p);
        string range = new string((sbyte*)p, 1, 3);
        string encoded = new string((sbyte*)p, 0, 4, null);
        p[0] = 0;
        return Pack(all) ^ Pack(range) ^ (Pack(encoded) << 2);
    }

    public static unsafe int RejectRange(int x)
    {
        int* p = stackalloc int[1];
        p[0] = 0;
        try { return new string((char*)p, x < 0 ? -1 : 0, x < 0 ? 1 : -1).Length; }
        catch (ArgumentOutOfRangeException) { return x ^ 73; }
    }

    public static int Create(int x)
    {
        bool fold = x < 0;
        var first = StringComparer.Create(CultureInfo.InvariantCulture, fold);
        var second = StringComparer.Create(CultureInfo.InvariantCulture,
            fold ? CompareOptions.IgnoreCase : CompareOptions.None);
        return (first.Equals("ABC", "abc") ? 1 : 0) | (second.Equals("XYZ", "xyz") ? 2 : 0)
            | (first == second ? 4 : 0) | (first == StringComparer.InvariantCulture ? 8 : 0);
    }

    public static int Recognize(int x)
    {
        var comparer = x == 0 ? null : x < 0 ? StringComparer.OrdinalIgnoreCase :
            StringComparer.Create(CultureInfo.InvariantCulture, x == 1);
        bool known = StringComparer.IsWellKnownCultureAwareComparer(comparer, out var info, out var options);
        return (known ? 1 : 0) | (info == null ? 2 : 0) | ((int)options << 2);
    }

    public static int RejectCulture(int x)
    {
        try { return StringComparer.Create(null, x < 0).Compare("a", "b"); }
        catch (ArgumentNullException) { return x ^ 19; }
    }
}
