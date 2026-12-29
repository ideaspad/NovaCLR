using System;
using System.Text.RegularExpressions;

public static class Regex32Cases
{
    private const RegexOptions Fold = RegexOptions.IgnoreCase | RegexOptions.CultureInvariant;
    private static int Mix(int h, int item) => unchecked(h * 31 + item);
    private static int Digest(string text)
    {
        int h = 17;
        for (int i = 0; i < text.Length; ++i) h = Mix(h, text[i]);
        return h;
    }

    private static string Input(int x) => x == 0 ? "x12--ABC3" : x == 1 ? "aaa009bb1 " :
        x == -1 ? "" : x < 0 ? "zzz\nX4\nabc" : "!Q1,aa23,bb4...";

    public static int TestStrings(int x)
    {
        string input = Input(x);
        const string pattern = @"[a-z]+\d{1,2}";
        var timeout = TimeSpan.FromSeconds(5);
        int h = Regex.IsMatch(input, pattern) ? 3 : 7;
        h = Mix(h, Regex.IsMatch(input, pattern, Fold) ? 11 : 13);
        h = Mix(h, Regex.IsMatch(input, pattern, Fold, timeout) ? 17 : 19);
        h = Mix(h, Regex.Count(input, pattern));
        h = Mix(h, Regex.Count(input, pattern, Fold));
        return Mix(h, Regex.Count(input, pattern, Fold, timeout));
    }

    public static int TestSpans(int x)
    {
        ReadOnlySpan<char> input = Input(x).AsSpan();
        const string pattern = @"(?:ab|a|x)[a-z]*?\d+";
        var timeout = TimeSpan.FromSeconds(5);
        int h = Regex.IsMatch(input, pattern) ? 3 : 7;
        h = Mix(h, Regex.IsMatch(input, pattern, Fold) ? 11 : 13);
        h = Mix(h, Regex.IsMatch(input, pattern, Fold, timeout) ? 17 : 19);
        h = Mix(h, Regex.Count(input, pattern));
        h = Mix(h, Regex.Count(input, pattern, Fold));
        return Mix(h, Regex.Count(input, pattern, Fold, timeout));
    }

    public static int InstanceQueries(int x)
    {
        string input = Input(x);
        int start = input.Length / 2;
        var re = new Regex(@"^x\d|a{1,3}|\b\w+$", Fold | RegexOptions.Multiline, TimeSpan.FromSeconds(7));
        int h = re.IsMatch(input) ? 1 : 3;
        h = Mix(h, re.IsMatch(input, start) ? 5 : 7);
        h = Mix(h, re.IsMatch(input.AsSpan()) ? 11 : 13);
        h = Mix(h, re.IsMatch(input.AsSpan(), start) ? 17 : 19);
        h = Mix(h, re.Count(input));
        h = Mix(h, re.Count(input.AsSpan()));
        h = Mix(h, re.Count(input.AsSpan(), start));
        h = Mix(h, (int)re.Options + (re.RightToLeft ? 23 : 29));
        return Mix(h, (int)re.MatchTimeout.Ticks);
    }

    public static int Names(int x)
    {
        var re = new Regex(x < 0 ? "(?<letter>[a-z])(x)?(?<num>[0-9]*)" : "([a-z])([0-9]*)");
        string[] names = re.GetGroupNames();
        int[] numbers = re.GetGroupNumbers();
        int h = names.Length;
        for (int i = 0; i < numbers.Length; ++i)
        {
            h = Mix(h, Digest(names[i]));
            h = Mix(h, Digest(re.GroupNameFromNumber(numbers[i])));
            h = Mix(h, re.GroupNumberFromName(names[i]));
        }
        h = Mix(h, re.GroupNumberFromName("none"));
        return Mix(h, re.GroupNameFromNumber(-1).Length);
    }

    public static int StaticMatches(int x)
    {
        string input = Input(x);
        const string pattern = @"[a-z]([0-9])+";
        var timeout = TimeSpan.FromSeconds(3);
        Match first = Regex.Match(input, pattern);
        Match folded = Regex.Match(input, pattern, Fold);
        Match last = Regex.Match(input, pattern, Fold, timeout);
        int h = Mix(first.Index, folded.Length);
        h = Mix(h, Digest(last.Value));
        h = Mix(h, Regex.Matches(input, pattern).Count);
        h = Mix(h, Regex.Matches(input, pattern, Fold).Count);
        return Mix(h, Regex.Matches(input, pattern, Fold, timeout).Count);
    }

    public static int Region(int x)
    {
        string input = "(-" + Input(x) + "-)";
        var re = new Regex(@"^.*?$", RegexOptions.Multiline);
        Match first = re.Match(input, 2, input.Length - 4);
        Match next = first.NextMatch();
        int h = Mix(first.Index, first.Length);
        h = Mix(h, Digest(first.Value));
        h = Mix(h, next.Success ? next.Index : -1);
        h = Mix(h, re.Match(input, 2).Index);
        return Mix(h, re.Match(input).Length);
    }

    public static int MatchItems(int x)
    {
        string input = Input(x);
        var re = new Regex(@"\w+\d");
        MatchCollection matches = re.Matches(input);
        int h = matches.IsReadOnly ? 5 : 7;
        h = Mix(h, matches.IsSynchronized ? 11 : 13);
        for (int i = 0; i < matches.Count; ++i)
        {
            Match m = Match.Synchronized(matches[i]);
            h = Mix(h, m.Index);
            h = Mix(h, m.Length);
            h = Mix(h, m.ValueSpan[0]);
        }
        h = Mix(h, re.Matches(input, input.Length / 2).Count);
        return Mix(h, Match.Empty.Success ? 17 : 19);
    }

    public static int Groups(int x)
    {
        string input = "ab123" + Input(x);
        Match m = Regex.Match(input, @"(?<word>[a-z]+)(\d)+(?<optional>!)?");
        GroupCollection groups = m.Groups;
        int h = groups.Count;
        h = Mix(h, groups.IsReadOnly ? 1 : 3);
        h = Mix(h, groups.IsSynchronized ? 5 : 7);
        h = Mix(h, groups.ContainsKey("word") ? 11 : 13);
        h = Mix(h, groups.ContainsKey("none") ? 17 : 19);
        h = Mix(h, Digest(groups["word"].Name));
        h = Mix(h, groups["optional"].Success ? 23 : 29);
        h = Mix(h, groups["missing"].Length);
        Group digits = Group.Synchronized(groups[1]);
        CaptureCollection captures = digits.Captures;
        h = Mix(h, captures.IsReadOnly ? 31 : 37);
        h = Mix(h, captures.IsSynchronized ? 41 : 43);
        for (int i = 0; i < captures.Count; ++i)
        {
            Capture c = captures[i];
            h = Mix(h, c.Index);
            h = Mix(h, c.Length);
            h = Mix(h, Digest(c.Value));
        }
        return Mix(h, Digest(m.Result(@"${word}:$1:$$:$&:$'")));
    }

    public static int Replacements(int x)
    {
        const string pattern = @"([a-z]+)(\d+)";
        const string replacement = @"$2.$1/$+/$$";
        string input = Input(x);
        var timeout = TimeSpan.FromSeconds(5);
        var re = new Regex(pattern, Fold);
        int h = Digest(Regex.Replace(input, pattern, replacement));
        h = Mix(h, Digest(Regex.Replace(input, pattern, replacement, Fold)));
        h = Mix(h, Digest(Regex.Replace(input, pattern, replacement, Fold, timeout)));
        h = Mix(h, Digest(re.Replace(input, replacement)));
        h = Mix(h, Digest(re.Replace(input, replacement, 1)));
        return Mix(h, Digest(re.Replace(input, replacement, 2, input.Length / 2)));
    }

    private static int ArrayHash(string[] pieces)
    {
        int h = pieces.Length;
        for (int i = 0; i < pieces.Length; ++i) h = Mix(h, Digest(pieces[i]));
        return h;
    }

    public static int Splits(int x)
    {
        const string pattern = @"(\d+)|[a-z]{2,}";
        string input = Input(x);
        var timeout = TimeSpan.FromSeconds(5);
        var re = new Regex(pattern, Fold);
        int h = ArrayHash(Regex.Split(input, pattern));
        h = Mix(h, ArrayHash(Regex.Split(input, pattern, Fold)));
        h = Mix(h, ArrayHash(Regex.Split(input, pattern, Fold, timeout)));
        h = Mix(h, ArrayHash(re.Split(input)));
        h = Mix(h, ArrayHash(re.Split(input, 2)));
        return Mix(h, ArrayHash(re.Split(input, 0, input.Length / 2)));
    }

    public static int Escape(int x)
    {
        string input = Input(x) + "\t\n a#^[]{}()|+-$.*\\";
        string escaped = Regex.Escape(input);
        int h = Mix(Digest(escaped), Digest(Regex.Unescape(escaped)));
        h = Mix(h, Digest(Regex.Unescape(@"\x41\u03b1\040\e\a\b")));
        return Mix(h, Regex.IsMatch(input, escaped) ? 3 : 5);
    }

    public static int ClassBoundaries(int x)
    {
        string input = x == 0 ? "\u00a0A\u0301_\u0661" : x > 0 ? "汉字١٢３!" : "\u200d-42\t";
        int h = Regex.Count(input, @"\b");
        h = Mix(h, Regex.Count(input, @"\B"));
        h = Mix(h, Regex.Count(input, @"[\s\d_]+"));
        h = Mix(h, Regex.Count(input, @"\w+"));
        h = Mix(h, Regex.Count(input, @"[^0-9a-zA-Z]"));
        return Mix(h, Regex.Count(input, @"\S\D|\W"));
    }

    public static int ZeroWidth(int x)
    {
        string input = Input(x);
        int h = Digest(Regex.Replace(input, @"a*?", ":"));
        h = Mix(h, Regex.Count(input, @"^|$"));
        h = Mix(h, Regex.Count(input, @"\A.*\z", RegexOptions.Singleline));
        h = Mix(h, Regex.Count(input, @"\Z"));
        return Mix(h, ArrayHash(Regex.Split(input, "")));
    }

    public static int Errors(int x)
    {
        string input = Input(x);
        int h = 1;
        try { h += new Regex("x").Match(input, -1).Length; }
        catch (ArgumentOutOfRangeException) { h += 3; }
        try { h += Regex.Count(input, "x", Fold, TimeSpan.FromMilliseconds(0)); }
        catch (ArgumentOutOfRangeException) { h += 5; }
        try { h += Regex.Match(input, (string)null).Length; }
        catch (ArgumentNullException) { h += 7; }
        try { h += Regex.Matches(input, ".")[-1].Length; }
        catch (ArgumentOutOfRangeException) { h += 11; }
        return h;
    }

    private static int WithOptions(string input, RegexOptions options)
    {
        var re = new Regex(@" (a) # unnamed
            (?<letters>b+) ", options, Regex.InfiniteMatchTimeout);
        Match match = re.Match(input);
        return Mix(match.Index, match.Groups.Count) + (re.MatchTimeout == Regex.InfiniteMatchTimeout ? 3 : 5);
    }

    public static int Explicit(int x)
    {
        string input = Input(x) + "aBBabb";
        int h = WithOptions(input, Fold | RegexOptions.IgnorePatternWhitespace);
        return Mix(h, WithOptions(input, RegexOptions.ExplicitCapture | RegexOptions.IgnorePatternWhitespace));
    }

    public static int Cache(int x)
    {
        int old = Regex.CacheSize;
        int h = 0;
        try
        {
            Regex.CacheSize = x < 0 ? 0 : 1;
            h = Regex.Count(Input(x), @"\d") + Regex.CacheSize;
            h = Mix(h, Regex.Count(Input(x), @"\d"));
            h = Mix(h, Regex.Count(Input(x), @"\w"));
            try { Regex.CacheSize = -1; }
            catch (ArgumentOutOfRangeException) { h += 11; }
        }
        finally { Regex.CacheSize = old; }
        return h;
    }

    public static int Priority(int x)
    {
        string input = x == 0 ? "ababac" : x == 1 ? "aaaaab" :
            x == -1 ? "ab" : x < 0 ? "" : "aabaabcaaaaab";
        var re = new Regex(@"(a|aa)+b|(?<pair>ab)+?ac");
        Match m = re.Match(input);
        int h = Mix(m.Index, m.Length);
        if (m.Success)
        {
            h = Mix(h, m.Groups[1].Captures.Count);
            h = Mix(h, m.Groups["pair"].Captures.Count);
        }
        h = Mix(h, Regex.Count(input, @"(?:a|ab){1,3}?a?"));
        h = Mix(h, Regex.Count(input, @"(?:a|aa)+b"));
        return Mix(h, Digest(re.Replace(input, "$&[$1]")));
    }
}
