using System;
using System.Text.RegularExpressions;

public static class RegexExtra32Cases
{
    private const RegexOptions Options = RegexOptions.IgnoreCase | RegexOptions.CultureInvariant;
    private static int Mix(int h, int v) => unchecked((h * 31) + v);
    private static string Input(int x) => x == 0 ? "" : x == 1 ? ",A,,b," :
        x == -1 ? "abcD a z" : x < 0 ? "A" : "a,,,Baa";
    private static int Start(int x) => x == 0 ? 0 : x == -1 ? 3 : 1;

    public static int MatchOverloads(int x)
    {
        string text = Input(x);
        int h = 3;
        foreach (ValueMatch item in Regex.EnumerateMatches(text.AsSpan(), "[a-z]+"))
            h = Mix(h, Mix(item.Index, item.Length));
        foreach (ValueMatch item in Regex.EnumerateMatches(text.AsSpan(), "a+", Options))
            h = Mix(h, Mix(item.Index, item.Length));
        foreach (ValueMatch item in Regex.EnumerateMatches(text.AsSpan(), "[ab]+", Options,
                     Regex.InfiniteMatchTimeout))
            h = Mix(h, Mix(item.Index, item.Length));
        Regex instance = new Regex("a*", Options);
        foreach (ValueMatch item in instance.EnumerateMatches(text.AsSpan()))
            h = Mix(h, Mix(item.Index, item.Length));
        foreach (ValueMatch item in instance.EnumerateMatches(text.AsSpan(), Start(x)))
            h = Mix(h, Mix(item.Index, item.Length));
        return h;
    }

    public static int SplitOverloads(int x)
    {
        string text = Input(x);
        int h = 7;
        foreach (Range part in Regex.EnumerateSplits(text.AsSpan(), "(,)"))
            h = Mix(h, Mix(part.Start.Value, part.End.Value));
        foreach (Range part in Regex.EnumerateSplits(text.AsSpan(), "A+", Options))
            h = Mix(h, Mix(part.Start.Value, part.End.Value));
        foreach (Range part in Regex.EnumerateSplits(text.AsSpan(), "[ab]", Options,
                     Regex.InfiniteMatchTimeout))
            h = Mix(h, Mix(part.Start.Value, part.End.Value));
        Regex instance = new Regex("a*", Options);
        foreach (Range part in instance.EnumerateSplits(text.AsSpan()))
            h = Mix(h, Mix(part.Start.Value, part.End.Value));
        foreach (Range part in instance.EnumerateSplits(text.AsSpan(), 2))
            h = Mix(h, Mix(part.Start.Value, part.End.Value));
        foreach (Range part in instance.EnumerateSplits(text.AsSpan(), 3, Start(x)))
            h = Mix(h, Mix(part.Start.Value, part.End.Value));
        return h;
    }

    public static int MutableMatch(int x)
    {
        char[] data = "ZxXyXYZ".ToCharArray();
        Regex.ValueMatchEnumerator it = Regex.EnumerateMatches(data.AsSpan(1, 5), "[A-Z]+");
        int h = 0;
        data[1] = x < 0 ? 'B' : 'x';
        if (it.MoveNext()) h = Mix(h, Mix(it.Current.Index, it.Current.Length));
        Regex.ValueMatchEnumerator copy = it.GetEnumerator();
        data[3] = 'A';
        data[4] = 'c';
        if (it.MoveNext()) h = Mix(h, Mix(it.Current.Index, it.Current.Length));
        data[3] = 'b';
        while (copy.MoveNext()) h = Mix(h, Mix(copy.Current.Index, copy.Current.Length));
        return Mix(h, copy.MoveNext() ? 11 : 13);
    }

    public static int MutableSplit(int x)
    {
        char[] data = "x,a,,b,y".ToCharArray();
        Regex.ValueSplitEnumerator it = new Regex(",").EnumerateSplits(data.AsSpan(1, 6), 0, x < 0 ? 0 : 1);
        int h = 0;
        if (it.MoveNext()) h = Mix(h, Mix(it.Current.Start.Value, it.Current.End.Value));
        Regex.ValueSplitEnumerator copy = it.GetEnumerator();
        data[4] = 'c';
        while (it.MoveNext()) h = Mix(h, Mix(it.Current.Start.Value, it.Current.End.Value));
        data[4] = ',';
        while (copy.MoveNext()) h = Mix(h, Mix(copy.Current.Start.Value, copy.Current.End.Value));
        return Mix(h, copy.MoveNext() ? 17 : 19);
    }

    public static int EnumeratorLimits(int x)
    {
        Regex instance = new Regex(",");
        string value = Input(x);
        int h = 3;
        try { instance.EnumerateMatches(value.AsSpan(), value.Length + 1).MoveNext(); }
        catch (ArgumentOutOfRangeException) { h += 5; }
        try { instance.EnumerateSplits(value.AsSpan(), -1).MoveNext(); }
        catch (ArgumentOutOfRangeException) { h += 7; }
        try { instance.EnumerateSplits(value.AsSpan(), 0, -1).MoveNext(); }
        catch (ArgumentOutOfRangeException) { h += 11; }
        var single = instance.EnumerateSplits(value.AsSpan(), 1);
        try { if (single.MoveNext()) h += single.Current.End.Value; }
        catch (ArgumentOutOfRangeException) { h += 13; }
        Regex.ValueSplitEnumerator split = default;
        Regex.ValueMatchEnumerator match = default;
        if (!split.MoveNext()) h += 17;
        try { match.MoveNext(); }
        catch (NullReferenceException) { h += 19; }
        return h;
    }

    public static int EmptyAndUtf16(int x)
    {
        string text = x < 0 ? "X\U0001f605Z" : "\u03b1\u0300";
        ReadOnlySpan<char> span = text.AsSpan(1);
        int h = 43;
        foreach (ValueMatch item in Regex.EnumerateMatches(span, ".|$"))
            h = Mix(h, Mix(item.Index, item.Length));
        foreach (Range part in Regex.EnumerateSplits(span, ""))
            h = Mix(h, Mix(part.Start.Value, part.End.Value));
        return h;
    }

    private static int Digest(string text)
    {
        int h = text.Length;
        for (int i = 0; i < text.Length; ++i) h = Mix(h, text[i]);
        return h;
    }

    private static string Rewrite(Match m)
    {
        string s = m.Groups["tag"].Value;
        if (s.Length == 0) return null;
        Regex nested = new Regex("[Aa]");
        if (nested.IsMatch(s)) return m.Result("($&)");
        return s + "!";
    }

    private static string EmptyRewrite(Match m) => m.Index == 0 ? "$&" : "*";
    private static string ThrowRewrite(Match m) => throw new InvalidOperationException();

    public static int ReplaceCallback(int x)
    {
        string text = Input(x);
        string pattern = "(?<tag>[a-z]+)";
        MatchEvaluator evaluator = new MatchEvaluator(Rewrite);
        int h = Digest(Regex.Replace(text, pattern, evaluator));
        h = Mix(h, Digest(Regex.Replace(text, pattern, evaluator, Options)));
        h = Mix(h, Digest(Regex.Replace(text, pattern, evaluator, Options, Regex.InfiniteMatchTimeout)));
        Regex re = new Regex(pattern, Options);
        h = Mix(h, Digest(re.Replace(text, evaluator)));
        h = Mix(h, Digest(re.Replace(text, evaluator, 2)));
        h = Mix(h, Digest(re.Replace(text, evaluator, -1, Start(x))));
        return h;
    }

    public static int DirectCallback(int x)
    {
        string text = Input(x);
        Regex re = new Regex("(?<tag>.)");
        MatchEvaluator formatter = new MatchEvaluator(Rewrite);
        Match match = re.Match(text);
        string value = formatter.Invoke(match);
        int h = value == null ? 7 : Digest(value);
        MatchEvaluator empty = new MatchEvaluator(EmptyRewrite);
        h = Mix(h, Digest(Regex.Replace(text, "", empty)));
        h = Mix(h, Digest(Regex.Replace(text, ".", formatter)));
        return Mix(h, Digest(re.Replace(text, formatter, 0)));
    }

    public static int CallbackExceptions(int x)
    {
        var re = new Regex(".");
        MatchEvaluator evaluator = new MatchEvaluator(ThrowRewrite);
        int h = x;
        try { re.Replace("abc", evaluator); }
        catch (InvalidOperationException) { h += 3; }
        try { re.Replace("abc", evaluator, -2); }
        catch (ArgumentOutOfRangeException) { h += 5; }
        try { re.Replace("abc", evaluator, 1, 4); }
        catch (ArgumentOutOfRangeException) { h += 7; }
        try { Regex.Replace("abc", "a", (MatchEvaluator)null); }
        catch (ArgumentNullException) { h += 11; }
        try { evaluator.BeginInvoke(re.Match("x"), null, null); }
        catch (PlatformNotSupportedException) { h += 13; }
        try { evaluator.EndInvoke(null); }
        catch (PlatformNotSupportedException) { h += 17; }
        return h;
    }

    public static int GroupLookup(int x)
    {
        string text = x == 0 ? "" : x < 0 ? "abc" : "c";
        Match match = Regex.Match(text, "(?<key>ab)?c");
        GroupCollection groups = match.Groups;
        int h = 7;
        if (groups.TryGetValue("key", out Group key))
        {
            h = Mix(h, key.Success ? 3 : 5);
            h = Mix(h, key.Length);
        }
        else if (key == null) h += 11;
        if (groups.TryGetValue("0", out Group all)) h = Mix(h, all.Value.Length);
        if (!groups.TryGetValue("1", out Group missing) && missing == null) h += 17;
        if (!groups.TryGetValue("bad", out key) && key == null) h += 19;
        return h;
    }

    public static int OrdinalLookup(int x)
    {
        GroupCollection groups = Regex.Match(Input(x), "([A-Za-z]?)(.)?").Groups;
        int h = 13;
        if (groups.TryGetValue("1", out Group first)) h += first.Length;
        if (groups.TryGetValue("2", out Group second)) h = Mix(h, second.Success ? 23 : 29);
        if (groups.TryGetValue("01", out Group leading)) h = Mix(h, leading.Length);
        if (!groups.TryGetValue("3", out Group absent) && absent == null) h += 31;
        try { groups.TryGetValue(null, out _); }
        catch (ArgumentNullException) { h += 37; }
        return h;
    }
}
