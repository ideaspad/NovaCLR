using System;
using System.IO;

public static class IO27Cases
{
    public static int Unit(int x)
    {
        var r = new StringReader("A\ud83d\ude00");
        var a = r.Peek();
        if (a != r.Read() || r.Peek() != 0xd83d) return -1;
        int high = r.Read();
        int low = r.Read();
        return unchecked(a + x + high * 17 + low * 7 + r.Peek() + r.Read());
    }

    public static int Lines(int x)
    {
        TextReader r = new StringReader("\r\nalpha\rbeta\n\nlast");
        if (r.ReadLine() != "" || r.ReadLine() != "alpha" ||
            r.ReadLine() != "beta" || r.ReadLine() != "") return -1;
        var tail = r.ReadLine();
        if (r.ReadLine() != null || r.ReadToEnd() != "") return -2;
        return unchecked(x + tail.Length);
    }

    public static int Buffer(int x)
    {
        var r = new StringReader("abcdef");
        var b = new char[8];
        int a = r.Read(b, 2, x & 3);
        int n = r.ReadBlock(b, 0, 8);
        return a * 10000 + n * 100 + b[0] + b[5] + r.Read(b, 0, 8);
    }

    public static int Span(int x)
    {
        TextReader r = new StringReader("abcd");
        var b = new char[7];
        int n = r.Read(b.AsSpan(1, x & 3));
        int rest = r.ReadBlock(b.AsSpan(2, 5));
        return unchecked(x + n * 3 + rest * 7 + b[1] * 13 + b[2]);
    }

    public static int Shared(int x)
    {
        TextReader raw = new StringReader("abcd");
        var sync = TextReader.Synchronized(raw);
        if (TextReader.Synchronized(sync) != sync || raw == sync) return -1;
        int n = sync.Read() + raw.Read() * 3;
        return unchecked(x + n + sync.ReadToEnd().Length + raw.Peek());
    }

    public static int Closed(int x)
    {
        var raw = new StringReader("z");
        TextReader sync = TextReader.Synchronized(raw);
        sync.Close();
        raw.Dispose();
        try { return raw.Read(); }
        catch (ObjectDisposedException) { return x; }
    }

    public static int NullReader(int x)
    {
        var r = TextReader.Null;
        r.Close();
        if (TextReader.Null != r || r.ReadLine() != null || r.ReadToEnd() != "") return -1;
        return unchecked(x + r.Peek() + r.Read() + r.Read(new char[1], 0, 1));
    }

    public static int Constructor(int x)
    {
        try { return new StringReader(null).Peek(); }
        catch (ArgumentNullException ex) { return ex.ParamName == "s" ? x : -2; }
    }

    public static int Errors(int x)
    {
        var r = new StringReader("data");
        int result = 0;
        var b = new char[2];
        try { r.Read(null, 0, 0); }
        catch (ArgumentNullException ex) { if (ex.ParamName == "buffer") ++result; }
        try { r.Read(b, -1, 1); }
        catch (ArgumentOutOfRangeException ex) { if (ex.ParamName == "index") result += 2; }
        try { r.ReadBlock(b, 0, -1); }
        catch (ArgumentOutOfRangeException ex) { if (ex.ParamName == "count") result += 4; }
        try { r.Read(b, 1, 2); }
        catch (ArgumentException ex) { if (ex.ParamName == null) result += 8; }
        return unchecked(x + result + r.ReadToEnd().Length);
    }
}
