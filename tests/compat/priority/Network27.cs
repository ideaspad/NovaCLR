using System;
using System.Net.Http;

public static class Network27Cases
{
    private static int Fold(string text, int x)
    {
        for (int i = 0; i < text.Length; ++i) x = unchecked(x * 31 + text[i]);
        return x;
    }

    public static int Builtins(int x)
    {
        int a = Fold(HttpMethod.Get.Method, Fold(HttpMethod.Head.Method, x));
        int b = Fold(HttpMethod.Put.Method, Fold(HttpMethod.Post.Method, a));
        int c = Fold(HttpMethod.Delete.Method, Fold(HttpMethod.Patch.Method, b));
        int d = Fold(HttpMethod.Connect.Method, Fold(HttpMethod.Options.Method, c));
        return Fold(HttpMethod.Trace.Method, Fold(HttpMethod.Query.Method, d));
    }

    public static int Construct(int x)
    {
        string text = x == 0 ? "get" : x < 0 ? "pAtCH" : "X-A!b'c";
        var a = new HttpMethod(text);
        if (!ReferenceEquals(a.Method, text)) return 31;
        if (ReferenceEquals(a, new HttpMethod(text))) return 32;
        return Fold(a.ToString(), x);
    }

    public static int Parse(int x)
    {
        string s = x == 0 ? "_qUeRy" : x < 0 ? "_X-trace" : "_GeT";
        var a = HttpMethod.Parse(s.AsSpan(1));
        var b = HttpMethod.Parse(s.AsSpan(1));
        if (ReferenceEquals(a, b) != (x >= 0)) return -7;
        if (x > 0 && !ReferenceEquals(a, HttpMethod.Get)) return -8;
        return Fold(a.Method, x);
    }

    public static int Equivalent(int x)
    {
        var a = new HttpMethod(x < 0 ? "x-meTHod" : "get");
        var b = x < 0 ? new HttpMethod("X-Method") : HttpMethod.Get;
        if (!a.Equals(b) || a != b || a.GetHashCode() != b.GetHashCode()) return -1;
        if (a == HttpMethod.Connect || a.Equals(HttpMethod.Options)) return -2;
        if (!a.Equals((object)b)) return -3;
        return Fold(b.Method, x);
    }

    public static int Nulls(int x)
    {
        HttpMethod a = x < 0 ? HttpMethod.Post : null;
        HttpMethod b = x > 0 ? HttpMethod.Head : null;
        if (HttpMethod.Put.Equals((HttpMethod)null)) return -1;
        if (HttpMethod.Connect == null || null == HttpMethod.Put) return -2;
        return (a == b ? 3 : 5) + (a != b ? 7 : 11) ^ x;
    }

    public static int Invalid(int x)
    {
        try { _ = new HttpMethod(x < 0 ? "post " : x > 0 ? "bad:" : "é"); }
        catch (FormatException) { return x ^ 701; }
        return -1;
    }

    public static int Blank(int x)
    {
        try { _ = new HttpMethod(x == 0 ? null : x < 0 ? "" : " \r\n\t"); }
        catch (ArgumentNullException e) { return Fold(e.ParamName, x); }
        catch (ArgumentException e) { return Fold(e.ParamName, ~x); }
        return -1;
    }

    public static int InvalidParse(int x)
    {
        string s = x < 0 ? "x: y" : x == 0 ? "x" : "x ";
        try { _ = HttpMethod.Parse(s.AsSpan(1)); }
        catch (FormatException) { return x ^ 111; }
        catch (ArgumentException e) { return Fold(e.ParamName, x); }
        return -1;
    }
}
