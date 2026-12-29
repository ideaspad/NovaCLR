#nullable disable
using System;
using System.Buffers;

public static class SpanSearchCases
{
    private static string Input(int x)
    {
        if (x == 0) return "";
        if (x == 1) return "zzABC|bc|";
        if (x == -1) return "A,ab,abc";
        if (x < 0) return "x\U00010400Y\u03a3";
        return "\0|\ud800\udfff,,";
    }

    public static int ReadOnly(int x)
    {
        string[] words = new string[6];
        words[1] = "bc";
        words[2] = "ab";
        words[3] = "\U00010428";
        words[4] = "\udfff";
        var selected = new ReadOnlySpan<string>(words, 1, 4);
        SearchValues<string> exact = SearchValues.Create(selected, StringComparison.Ordinal);
        SearchValues<string> fold = SearchValues.Create(selected, StringComparison.OrdinalIgnoreCase);
        words[1] = null;
        words[2] = "";
        ReadOnlySpan<char> source = ("<" + Input(x) + ">").AsSpan(1, Input(x).Length);
        int a = source.IndexOfAny(exact);
        int b = source.IndexOfAny(fold);
        return a * 1000 + b * 10 + (source.ContainsAny(exact) ? 1 : 0) + (source.ContainsAny(fold) ? 2 : 0);
    }

    public static int Writable(int x)
    {
        string[] terms = new string[3];
        terms[0] = ",,";
        terms[1] = "|";
        terms[2] = x == 0 ? "" : "\0";
        var search = SearchValues.Create(terms, StringComparison.Ordinal);
        char[] data = ("!" + Input(x)).ToCharArray();
        Span<char> source = data.AsSpan(1);
        int result = source.IndexOfAny(search) * 31 + (source.ContainsAny(search) ? 1 : 0);
        if (!source.IsEmpty) source[0] = '|';
        return result * 31 + source.IndexOfAny(search);
    }

    public static int Empty(int x)
    {
        SearchValues<string> none = SearchValues.Create(ReadOnlySpan<string>.Empty, StringComparison.Ordinal);
        string[] terms = new string[2];
        terms[0] = "ab";
        terms[1] = "";
        var empty = SearchValues.Create(terms, StringComparison.OrdinalIgnoreCase);
        var text = Input(x).AsSpan();
        return text.IndexOfAny(none) + 31 * text.IndexOfAny(empty) +
            (text.ContainsAny(none) ? 2 : 0) + (text.ContainsAny(empty) ? 4 : 0);
    }

    public static int Split(int x)
    {
        char[] delimiters = ",|".ToCharArray();
        SearchValues<char> values = SearchValues.Create(delimiters);
        delimiters[0] = 'a';
        delimiters[1] = 'b';
        var it = Input(x).AsSpan().SplitAny(values);
        int hash = 1;
        while (it.MoveNext())
        {
            Range range = it.Current;
            hash = unchecked(hash * 31 + range.Start.Value * 17 + range.End.Value);
        }
        return hash;
    }

    public static int SplitEmpty(int x)
    {
        var empty = SearchValues.Create(ReadOnlySpan<char>.Empty);
        var it = (" " + Input(x) + " ").AsSpan().SplitAny(empty);
        int count = 0;
        while (it.MoveNext()) count += 100 + it.Current.End.Value;
        return count;
    }

    public static int NullValues(int x)
    {
        SearchValues<string> words = null;
        SearchValues<char> chars = null;
        int stage = 1;
        try
        {
            if (x == 0) return Input(x).AsSpan().IndexOfAny(words);
            if (x == 1) return Input(x).AsSpan().ContainsAny(words) ? -2 : -3;
            var it = Input(x).AsSpan().SplitAny(chars);
            stage = 2;
            return it.MoveNext() ? -4 : -5;
        }
        catch (ArgumentNullException) { return stage; }
    }

    public static int Invalid(int x)
    {
        string[] words = new string[1];
        if (x != 0) words[0] = "abc";
        try
        {
            StringComparison comparison = x == 0 ? StringComparison.Ordinal :
                x == 1 ? StringComparison.InvariantCulture : (StringComparison)77;
            var search = SearchValues.Create(words, comparison);
            return Input(x).AsSpan().IndexOfAny(search);
        }
        catch (ArgumentNullException) { return 100; }
        catch (ArgumentException) { return 200; }
    }
}
