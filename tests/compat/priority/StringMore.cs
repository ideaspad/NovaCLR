#nullable disable
using System;
using System.Collections.Generic;
using System.Globalization;

public static class StringMoreCases
{
    private static int Hash(string value)
    {
        int h = value.Length + 1;
        for (int i = 0; i < value.Length; ++i) h = unchecked(h * 31 + value[i]);
        return h;
    }

    private static int Parts(string[] values)
    {
        int h = values.Length;
        for (int i = 0; i < values.Length; ++i) h = unchecked(h * 13 + Hash(values[i]));
        return h;
    }

    private static char[] Delimiters()
    {
        var chars = new char[3];
        chars[0] = ':';
        chars[1] = ',';
        chars[2] = ':';
        return chars;
    }

    public static int CharConstruction(int x)
    {
        var chars = "a\0\ud83d\ude00z".ToCharArray();
        chars[1] = (char)x;
        string snapshot = new string(chars);
        chars[1] = '!';
        var part = snapshot.ToCharArray(1, 3);
        return Hash(snapshot) ^ Hash(new string(chars, 1, 3)) ^ Hash(new string(part));
    }

    public static int EmptyString(int x)
    {
        string value = new string((char[])null);
        return object.ReferenceEquals(value, string.Empty) && string.Empty.Length == 0 ? x : 17;
    }

    public static int ArrayCopy(int x)
    {
        var dest = "------".ToCharArray();
        "ABCDE".CopyTo(x & 1, dest, 2, 3);
        return Hash(new string(dest));
    }

    public static int SpanCopy(int x)
    {
        var dest = new char[5];
        Span<char> view = dest;
        "abcd".CopyTo(view);
        bool success = (x < 0 ? "XY" : "123456").TryCopyTo(view);
        ReadOnlySpan<char> input = dest;
        return Hash(new string(input)) ^ (success ? 1 : 0);
    }

    public static int SpanConcat(int x)
    {
        ReadOnlySpan<char> a = x < 0 ? "abc" : "";
        ReadOnlySpan<char> b = "\0\ud83d\ude00";
        return Hash(string.Concat(a, b)) ^ Hash(string.Concat(b, a, b)) ^ Hash(string.Concat(a, b, b, a));
    }

    public static int FindAny(int x)
    {
        string text = ":a,b::z";
        var units = Delimiters();
        int start = x & 1;
        return text.IndexOfAny(units) + 11 * text.IndexOfAny(units, start)
             + 23 * text.IndexOfAny(units, start, 2) + 37 * text.LastIndexOfAny(units)
             + 41 * text.LastIndexOfAny(units, start + 3) + 53 * text.LastIndexOfAny(units, 4, 2);
    }

    public static int TrimSet(int x)
    {
        var delimiters = x < 0 ? null : Delimiters();
        string text = x < 0 ? "\u2002\tABC\n" : "::ABC,:";
        return Hash(text.Trim(delimiters)) ^ Hash(text.TrimStart(delimiters)) ^ Hash(text.TrimEnd(delimiters));
    }

    private static string[] Items(int x)
    {
        var items = new string[4];
        items[0] = x < 0 ? "A" : "";
        items[2] = "B";
        items[3] = ":";
        return items;
    }

    public static int ArrayJoin(int x)
    {
        var items = Items(x);
        return Hash(string.Join("::", items)) ^ Hash(string.Join('|', items))
             ^ Hash(string.Join(":", items, 1, 2)) ^ Hash(string.Join(',', items, 0, 3))
             ^ Hash(string.Concat(items));
    }

    public static int EnumerableJoin(int x)
    {
        var items = Items(x);
        return Hash(string.Join("::", (IEnumerable<string>)items)) ^ Hash(string.Join(':', (IEnumerable<string>)items))
             ^ Hash(string.Concat((IEnumerable<string>)items)) ^ Hash(string.Join<string>("!", items))
             ^ (3 * Hash(string.Concat<string>(items)));
    }

    public static int ObjectJoin(int x)
    {
        object[] items = new object[3];
        items[0] = x < 0 ? "A" : "";
        items[2] = "BC";
        return Hash(string.Join("::", items)) ^ Hash(string.Join('|', items)) ^ Hash(string.Concat(items))
             ^ Hash(string.Format("{0}:{1}:{2}", items))
             ^ Hash(string.Format((IFormatProvider)null, "{2,-4}/{0}", items));
    }

    public static int SplitArray(int x)
    {
        string source = ":A, ,B::C,";
        var separators = Delimiters();
        var options = (StringSplitOptions)(x & 3);
        return Parts(source.Split(separators)) ^ Parts(source.Split(separators, 3))
             ^ Parts(source.Split(separators, options)) ^ Parts(source.Split(separators, 2, options));
    }

    public static int SplitCharacters(int x)
    {
        string source = " :A: :B::C:";
        var options = (StringSplitOptions)(x & 3);
        return Parts(source.Split(':', options)) ^ Parts(source.Split(':', 2, options));
    }

    public static int SplitStrings(int x)
    {
        string source = "::A:: :B::C:";
        var options = (StringSplitOptions)(x & 3);
        string[] separators = new string[3];
        separators[0] = "::";
        separators[2] = ":";
        return Parts(source.Split("::", options)) ^ Parts(source.Split("::", 2, options))
             ^ Parts(source.Split(separators, options)) ^ Parts(source.Split(separators, 2, options));
    }

    public static int SplitSpan(int x)
    {
        ReadOnlySpan<char> separators = x < 0 ? ":," : "";
        return Parts(" a:b, \tc".Split(separators));
    }

    public static int OrdinalOptions(int x)
    {
        var options = x < 0 ? CompareOptions.Ordinal : CompareOptions.OrdinalIgnoreCase;
        return string.Compare("Alpha", "alpha", null, options)
             + 7 * string.Compare("AAB", 1, "Xac", 1, 2, null, options);
    }

    public static int RejectNegative(int x)
    {
        try { return "abcd".IndexOfAny(Delimiters(), x | int.MinValue); }
        catch (ArgumentOutOfRangeException) { return x ^ 47; }
    }

    public static int RejectOptions(int x)
    {
        try { return "ab".Split(',', (StringSplitOptions)(x | 4)).Length; }
        catch (ArgumentException) { return x ^ 49; }
    }

    public static int RejectArray(int x)
    {
        try { return new string((char[])null, 0, 0).Length; }
        catch (ArgumentNullException) { return x ^ 41; }
    }
}
