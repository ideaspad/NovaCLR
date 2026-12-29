#pragma warning disable CS0618
using System;
using System.Net;

public static class Network24Cases
{
    private static int Fold(string text, int x)
    {
        for (int i = 0; i < text.Length; i++) x = unchecked(x * 31 + text[i]);
        return x;
    }

    public static int Encode(int x)
    {
        string input = x < 0 ? "<a href=\"'&'\"> + ©\u00a0éÿ" : "\u009fĀ汉字\U0001F600&copy;";
        return Fold(WebUtility.HtmlEncode(input), x);
    }

    public static int Decode(int x)
    {
        string input = x == 0 ? "&lt;&amp;&gt;&quot;&apos;&#39;" :
            (x < 0 ? "&nbsp;&Ouml;&euro;&Alpha;&alpha;&spades;" : "&rarr;&zwnj;&thetasym;&sum;&divide;");
        return Fold(WebUtility.HtmlDecode(input), x);
    }

    public static int Numeric(int x)
    {
        string input = x < 0 ? "&#0;&#x0;&#xD7FF;&#xe000;&#xffff;&#X10ffff;" : "&# +65;&#32 ;&#-0;&#x0041;&#128512;";
        return Fold(WebUtility.HtmlDecode(input), x);
    }

    public static int Invalid(int x)
    {
        string input = x == 0 ? "&AMP;&;&&lt;&amp;lt;&quot&copy;tail&" : (x < 0 ?
            "&#x110000;&#xD800;&#1114112;&#-1;&#4294967361;" : "&#x 41;&#x+41;&#;&#x;&#99&bogus;&amp");
        return Fold(WebUtility.HtmlDecode(input), x);
    }

    public static int Identity(int x)
    {
        string safe = x < 0 ? "plain 汉字" : "";
        if (WebUtility.HtmlEncode(null) != null || WebUtility.HtmlDecode(null) != null) return -1;
        if (!ReferenceEquals(WebUtility.HtmlEncode(safe), safe)) return -2;
        if (!ReferenceEquals(WebUtility.HtmlDecode(safe), safe)) return -3;
        string unknown = "&unknown;";
        return x ^ (ReferenceEquals(WebUtility.HtmlDecode(unknown), unknown) ? 123 : 456);
    }

    public static int RoundTrip(int x)
    {
        string input = x < 0 ? "\U00010000\U0010ffff©&lt;" : "\u0000\u0080\u00a0\u00ff\u0100\uffff>";
        return Fold(WebUtility.HtmlDecode(WebUtility.HtmlEncode(input)), x);
    }

    public static int Escaped(int x)
    {
        bool encoded = x < 0;
        var u = new Uri(encoded ? "https://e.org/a%20b?x%20y#z" : "https://e.org/a b?x y#z", encoded);
        return Fold(u.AbsoluteUri, Fold(u.OriginalString, Fold(u.ToString(), u.UserEscaped ? x : ~x)));
    }

    public static int Relative(int x)
    {
        var root = new Uri("https://E.org/dir/sub/file");
        var u = new Uri(root, x < 0 ? "../dir/a%20b" : "/root/space x?q=1", x < 0);
        return Fold(u.AbsoluteUri, Fold(u.LocalPath, Fold(u.OriginalString, u.UserEscaped ? x : ~x)));
    }

    public static int NullAddress(int x)
    {
        try { _ = new Uri((string)null, x < 0); }
        catch (ArgumentNullException e) { return Fold(e.ParamName, x); }
        return -1;
    }

    public static int NullBase(int x)
    {
        try { _ = new Uri(null, "file", x < 0); }
        catch (ArgumentNullException e) { return Fold(e.ParamName, x); }
        return -1;
    }
}
