using System;
using System.Globalization;
using System.IO;
using System.Text;

public static class IO28Cases
{
    public static int SharedBuilder(int x)
    {
        var sb = new StringBuilder("alpha");
        var w = new StringWriter(sb);
        w.Write('!');
        string snapshot = w.ToString();
        w.Write("tail");
        sb.Append('?');
        if (snapshot != "alpha!" || w.GetStringBuilder() != sb) return -1;
        return unchecked(x + w.ToString().Length * 11 + sb.Length);
    }

    public static int NewLines(int x)
    {
        var w = new StringWriter();
        w.NewLine = "|";
        w.WriteLine("a");
        w.WriteLine('b');
        w.WriteLine();
        if (w.NewLine != "|" || w.ToString() != "a|b||") return -1;
        w.NewLine = "";
        w.WriteLine("c");
        return unchecked(w.ToString().Length + x);
    }

    public static int ArrayWrites(int x)
    {
        var w = new StringWriter();
        w.NewLine = ":";
        // Exercise the writer independently of Roslyn's FieldRVA array initialization.
        var b = "xyz".ToCharArray();
        w.Write(b);
        w.Write(b, x & 1, 2);
        w.WriteLine(b);
        w.WriteLine(b, 1, 2);
        string s = w.ToString();
        return s[3] + 7 * s.Length + s[9];
    }

    public static int SpanWrites(int x)
    {
        var w = new StringWriter();
        w.NewLine = "/";
        w.Write("abcd".AsSpan(x & 1, 2));
        w.WriteLine("def".AsSpan(1));
        var s = w.ToString();
        return s[0] + 11 * s.Length + s[3];
    }

    public static int BuilderWrites(int x)
    {
        var w = new StringWriter(new StringBuilder(), CultureInfo.InvariantCulture);
        var source = new StringBuilder("ab");
        w.NewLine = "#";
        w.Write(source);
        source.Append('c');
        w.WriteLine(source);
        if (w.ToString() != "ababc#") return -1;
        return unchecked(x + w.GetStringBuilder().Length);
    }

    public static int Signed(int x)
    {
        var w = new StringWriter(CultureInfo.InvariantCulture);
        w.NewLine = ";";
        w.Write(x);
        w.WriteLine((long)x);
        w.Write((long)x);
        w.WriteLine(x);
        w.Write(x == 0);
        w.WriteLine(x < 0);
        return w.ToString().Length;
    }

    public static int Unsigned(int x)
    {
        var w = new StringWriter();
        w.NewLine = "x";
        uint n = unchecked((uint)x);
        w.Write(n);
        w.WriteLine((ulong)n);
        w.Write((ulong)n);
        w.WriteLine(n);
        return w.ToString().Length;
    }

    public static int Real(int x)
    {
        var w = new StringWriter(CultureInfo.InvariantCulture);
        w.NewLine = ":";
        w.Write(3.25f);
        w.WriteLine(-2.5f);
        w.Write(-1.75);
        w.WriteLine(8.5);
        w.Write(3.5m);
        w.WriteLine(2.25m);
        return unchecked(x + w.ToString().Length);
    }

    public static int Sync(int x)
    {
        var w = new StringWriter();
        var s = TextWriter.Synchronized(w);
        if (s == w || TextWriter.Synchronized(s) != s) return -2;
        s.NewLine = "!";
        s.Write('a');
        w.Write('b');
        s.WriteLine("c");
        s.Flush();
        if (w.ToString() != "abc!") return -1;
        s.Close();
        w.Dispose();
        try { w.Write("closed"); }
        catch (ObjectDisposedException) { return unchecked(x + w.ToString().Length); }
        return -3;
    }

    public static int Null(int x)
    {
        var w = TextWriter.Null;
        w.Write("ignored");
        w.WriteLine("ignored");
        w.Dispose();
        w.Write('x');
        return TextWriter.Null == w ? x : -1;
    }

    public static int Errors(int x)
    {
        var w = new StringWriter();
        int bits = 0;
        try { w.Write(null, 0, 0); }
        catch (ArgumentNullException e) { if (e.ParamName == "buffer") bits += 1; }
        try { w.Write(new char[1], -1, 0); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "index") bits += 2; }
        try { w.Write(new char[2], 1, -1); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "count") bits += 4; }
        try { w.Write(new char[1], 0, 2); }
        catch (ArgumentException) { bits += 8; }
        try { return new StringWriter((StringBuilder)null).ToString().Length; }
        catch (ArgumentNullException e) { if (e.ParamName == "sb") bits += 16; }
        return unchecked(x + bits + w.ToString().Length);
    }
}
