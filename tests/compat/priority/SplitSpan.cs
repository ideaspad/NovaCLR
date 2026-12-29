#nullable disable
using System;

public static class SplitSpanCases
{
    private static string Input(int x)
    {
        if (x == 0) return "";
        if (x == 1) return "|a||b|";
        if (x == -1) return " \t a \u3000 b \r";
        if (x < 0) return "||b||  x || y ";
        return "a\0b|\ud800|\udfff||";
    }

    public static int Characters(int x)
    {
        string padded = "[" + Input(x) + "]";
        var it = padded.AsSpan(1, padded.Length - 2).Split('|');
        int hash = it.Source.Length;
        while (it.MoveNext())
        {
            var copy = it.GetEnumerator();
            Range part = it.Current;
            hash = unchecked(hash * 31 + part.Start.Value + part.End.Value * 17);
            hash = unchecked(hash * 31 + (copy.MoveNext() ? copy.Current.End.Value : -1));
        }
        return hash ^ it.Current.Start.Value ^ (it.MoveNext() ? 1 : 0);
    }

    public static int Sequence(int x)
    {
        ReadOnlySpan<char> separator = x == -1 ? "" : "||";
        int hash = 1;
        foreach (Range part in Input(x).AsSpan().Split(separator))
            hash = unchecked(hash * 31 + part.Start.Value * 17 + part.End.Value);
        return hash;
    }

    public static int Any(int x)
    {
        ReadOnlySpan<char> separators = x == -1 ? "" : "|b";
        var it = Input(x).AsSpan().SplitAny(separators);
        int hash = 1;
        while (it.MoveNext())
        {
            Range part = it.Current;
            ReadOnlySpan<char> source = it.Source;
            int start = part.Start.Value;
            hash = unchecked(hash * 31 + (start < part.End.Value ? source[start] : -1));
        }
        return hash;
    }

    public static int Destination(int x)
    {
        ReadOnlySpan<char> source = Input(x);
        Range[] data = new Range[6];
        Span<Range> all = data;
        int hash = all.Length;
        for (int n = 0; n <= 4; ++n)
        {
            Span<Range> dest = all.Slice(1, n);
            for (int flags = 0; flags <= 3; ++flags)
            {
                int count = source.Split(dest, '|', (StringSplitOptions)flags);
                hash = unchecked(hash * 31 + count);
                for (int i = 0; i < count; ++i)
                {
                    Range r = data[i + 1];
                    hash = unchecked(hash * 31 + r.Start.Value * 17 + r.End.Value);
                }
            }
        }
        return hash;
    }

    public static int SplitStrings(int x)
    {
        ReadOnlySpan<char> source = Input(x);
        Range[] data = new Range[4];
        Span<Range> all = data;
        int count = source.Split(all.Slice(1), "||",
            StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries);
        int hash = count;
        for (int i = 0; i < count; ++i)
        {
            Range r = data[i + 1];
            hash = unchecked(hash * 31 + r.Start.Value * 17 + r.End.Value);
        }
        return hash;
    }

    public static int SplitWhitespace(int x)
    {
        ReadOnlySpan<char> source = Input(x);
        Range[] data = new Range[4];
        int count = source.SplitAny(data, x == -1 ? "" : "|b", StringSplitOptions.TrimEntries);
        int hash = count;
        for (int i = 0; i < count; ++i)
        {
            Range r = data[i];
            hash = unchecked(hash * 31 + r.Start.Value * 17 + r.End.Value);
        }
        return hash;
    }

    public static int StringList(int x)
    {
        string[] separators = new string[4];
        separators[0] = "||";
        separators[1] = "|";
        separators[2] = "";
        Range[] data = new Range[4];
        ReadOnlySpan<char> source = Input(x);
        int count = source.SplitAny(data, separators, StringSplitOptions.RemoveEmptyEntries);
        int hash = count;
        for (int i = 0; i < count; ++i)
        {
            Range r = data[i];
            hash = unchecked(hash * 31 + r.Start.Value * 17 + r.End.Value);
        }
        return hash;
    }

    public static int Invalid(int x)
    {
        try { return Input(x).AsSpan().Split(new Range[2], '|', (StringSplitOptions)8); }
        catch (ArgumentException) { return 83; }
    }
}
