#nullable disable
using System;
using System.Text;

public static class CompositeCases
{
    private static int Hash(string s)
    {
        int hash = s.Length;
        for (int i = 0; i < s.Length; ++i) hash = unchecked(hash * 31 + s[i]);
        return hash;
    }

    private static string Input(int x)
    {
        if (x == 0) return null;
        if (x == 1) return "";
        return x < 0 ? "\uD83D\uDE80" : "a\0\uDC00";
    }

    public static int Inspect(int x)
    {
        string s = x == 0 ? "nothing" : x < 0 ? "{{{3,-7:D4}}}" : "{0} {2} {1} {2}";
        CompositeFormat f = CompositeFormat.Parse(s);
        return ((object)f.Format == (object)s ? 123 : 0) + f.MinimumArgumentCount;
    }

    public static int Integers(int x)
    {
        var a = CompositeFormat.Parse("{{{0,8:X4}}}:{0:D4}");
        var b = CompositeFormat.Parse("{1,-5} ({0}) {1}");
        var c = CompositeFormat.Parse("{2:B4} {1:x} {0, 12:D6}");
        return Hash(string.Format(null, a, x)) ^ Hash(string.Format(null, b, x, ~x))
             ^ Hash(string.Format(null, c, x, ~x, x & 31));
    }

    public static int Append(int x)
    {
        var b = new StringBuilder();
        var f = CompositeFormat.Parse("{0,6:D3}");
        b.AppendFormat(null, f, x).AppendFormat(null, f, ~x);
        b.AppendFormat(null, CompositeFormat.Parse("[{1:x}/{0}]"), x, ~x);
        b.AppendFormat(null, CompositeFormat.Parse("{2}:{1}:{0}"), x, ~x, 42);
        return Hash(b.ToString());
    }

    public static int Literal(int x)
    {
        var f = CompositeFormat.Parse(x < 0 ? "{{ok}}" : "plain");
        var b = new StringBuilder();
        b.AppendFormat(null, f, x);
        return Hash(b.ToString()) + Hash(string.Format(null, f, x)) * 17;
    }

    public static int Array(int x)
    {
        var args = new object[3];
        args[0] = Input(x);
        args[2] = x;
        var f = CompositeFormat.Parse("{{{0,-4}}} {1,2} {2:X8}");
        var b = new StringBuilder();
        b.Append("a").AppendFormat(null, f, args);
        return Hash(b.ToString()) * 31 + Hash(string.Format(null, f, args));
    }

    public static int Spans(int x)
    {
        var args = new object[2];
        args[0] = "abc";
        args[1] = Input(x);
        ReadOnlySpan<object> span = args;
        var f = CompositeFormat.Parse("{{{0,-4}}} {1,2}");
        var b = new StringBuilder();
        b.AppendFormat(null, f, span).AppendFormat("{1}/{0}", span);
        b.AppendFormat(null, "{1}/{0}", span);
        return Hash(b.ToString()) ^ Hash(string.Format(null, f, span))
            ^ Hash(string.Format("{0}", span)) ^ Hash(string.Format(null, "{1}", span));
    }

    public static int Write(int x)
    {
        var a = new char[80];
        Span<char> s = a;
        int hash = 0;
        if (s.TryWrite(null, CompositeFormat.Parse("{0,6:D3}"), out int n, x)) hash += n;
        if (s.TryWrite(null, CompositeFormat.Parse("{0}:{1:X}"), out n, x, ~x)) hash += n * 13;
        if (s.TryWrite(null, CompositeFormat.Parse("{2}-{0} {1}"), out n, x, ~x, x & 7)) hash += n * 17;
        for (int i = 0; i < a.Length; ++i) hash = unchecked(hash * 31 + a[i]);
        return hash;
    }

    public static int WriteObjects(int x)
    {
        var args = new object[2];
        args[0] = Input(x);
        args[1] = "z";
        var a = new char[24];
        Span<char> s = a;
        var f = CompositeFormat.Parse("[{1} {0}]");
        int hash = s.TryWrite(null, f, out int n, args) ? n : -1;
        if (s.TryWrite(null, f, out n, (ReadOnlySpan<object>)args)) hash += n * 17;
        for (int i = 0; i < a.Length; ++i) hash = unchecked(hash * 31 + a[i]);
        return hash;
    }

    public static int ShortWrite(int x)
    {
        int hash = 0;
        var f = CompositeFormat.Parse("a{0,5}b");
        for (int size = 0; size <= 9; ++size)
        {
            var a = new char[size];
            Span<char> s = a;
            hash = unchecked(hash * 17 + (s.TryWrite(null, f, out int n, x) ? n : ~n));
            for (int i = 0; i < a.Length; ++i) hash = unchecked(hash * 31 + a[i]);
        }
        return hash;
    }

    public static int Bad(int x)
    {
        string bad = x == 0 ? "{" : x == 1 ? "}" : x == -1 ? "{ 0}" : x < 0 ? "{0,+2}" : "{1:x{z}";
        int hash = 0;
        try { hash += CompositeFormat.Parse(bad).MinimumArgumentCount; }
        catch (FormatException) { hash += 1; }
        try { hash += CompositeFormat.Parse(null).MinimumArgumentCount; }
        catch (ArgumentNullException) { hash += 2; }
        var f = CompositeFormat.Parse("prefix {1}");
        var b = new StringBuilder();
        try { b.AppendFormat(null, f, x); }
        catch (FormatException) { hash += 4; }
        try { hash += string.Format(null, f, x).Length; }
        catch (FormatException) { hash += 8; }
        return hash + b.Length * 31;
    }
}
