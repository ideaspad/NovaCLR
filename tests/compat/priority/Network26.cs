using System;
using System.Net;
using System.Web;

public static class Network26Cases
{
    private static int Fold(string text, int x)
    {
        if (text == null) return x ^ 903;
        for (int i = 0; i < text.Length; i++) x = unchecked(x * 31 + text[i]);
        return x;
    }

    private static int Bytes(byte[] data, int x)
    {
        if (data == null) return x ^ 391;
        for (int i = 0; i < data.Length; i++) x = unchecked(x * 31 + data[i]);
        return x;
    }

    private static byte[] Sample(int x)
    {
        var data = new byte[9];
        data[0] = 65;
        data[1] = 37;
        data[2] = 97;
        data[3] = 70;
        data[4] = 43;
        data[5] = 32;
        data[6] = 255;
        data[7] = (byte)x;
        data[8] = 90;
        return data;
    }

    public static int Escape(int x)
    {
        string s = x == 0 ? null : x < 0 ? "<&>\"'汉😀" : "\u00a9\u00e0/a";
        return Fold(HttpUtility.HtmlAttributeEncode(s), Fold(HttpUtility.HtmlEncode(s), x));
    }

    public static int Entities(int x)
    {
        string s = x == 0 ? null : x < 0 ? "&#x1F600;&copy;&amp;" : "&#39;&bad;&#xD800;";
        return Fold(HttpUtility.HtmlDecode(s), x);
    }

    public static int Script(int x)
    {
        string s = x == 0 ? null : x < 0 ? "\"/\b\r\n\t\f\\\u0003" : "<>&'\u0085\u2028\u2029";
        return Fold(HttpUtility.JavaScriptStringEncode(s),
            Fold(HttpUtility.JavaScriptStringEncode(s, x <= 0), x));
    }

    public static int Form(int x)
    {
        string s = x == 0 ? null : x < 0 ? "A !()*-._~%2b/" : "a+é%+=😀";
        return Fold(HttpUtility.UrlEncode(s), Bytes(HttpUtility.UrlEncodeToBytes(s), x));
    }

    public static int FormDecode(int x)
    {
        string s = x == 0 ? null : x < 0 ? "%c3%a9%u00e9+%U1234%2b%xy" : "汉%ud83d%ude00%2f%ud800";
        return Fold(HttpUtility.UrlDecode(s), Bytes(HttpUtility.UrlDecodeToBytes(s), x));
    }

#pragma warning disable CS0618
    public static int UnicodeForm(int x)
    {
        string s = x == 0 ? null : x < 0 ? "汉😀 +!%~A" : "\u0007x/#:é";
        return Fold(HttpUtility.UrlEncodeUnicode(s), Bytes(HttpUtility.UrlEncodeUnicodeToBytes(s), x));
    }
#pragma warning restore CS0618

    public static int Path(int x)
    {
        string s = x == 0 ? null : x < 0 ? "/a+b c/é?q=汉 #" : "https://é.test/ç %20#汉 a";
        string mail = x < 0 ? "MailTo:a b@x.test/c d# a" : "mailto:/a b# c";
        return Fold(HttpUtility.UrlPathEncode(mail),
            Fold(HttpUtility.UrlPathEncode(s), Fold(HttpUtility.UrlPathEncode("a# 汉?+ /"), x)));
    }

    public static int BinaryForm(int x)
    {
        var data = Sample(x);
        var a = HttpUtility.UrlEncodeToBytes(data);
        var b = HttpUtility.UrlDecodeToBytes(data);
        return Fold(HttpUtility.UrlEncode(data), Bytes(a, Bytes(b, Bytes(data, x))));
    }

    public static int Slice(int x)
    {
        var data = Sample(x);
        int offset = x == 0 ? data.Length : x < 0 ? 1 : 2;
        int count = x == 0 ? 0 : 6;
        var a = HttpUtility.UrlEncodeToBytes(data, offset, count);
        var b = HttpUtility.UrlDecodeToBytes(data, offset, count);
        return Fold(HttpUtility.UrlEncode(data, offset, count), Bytes(a, Bytes(b, x)));
    }

    public static int NullBytes(int x)
    {
        byte[] data = null;
        if (HttpUtility.UrlEncode(data, x, 3) != null) return -1;
        if (HttpUtility.UrlDecodeToBytes(data, x, 0) != null) return -2;
        try { _ = HttpUtility.UrlEncodeToBytes(data, x, 3); }
        catch (ArgumentNullException e) { return Fold(e.ParamName, x); }
        return -3;
    }

    public static int Bounds(int x)
    {
        try { _ = HttpUtility.UrlDecodeToBytes(Sample(x), x < 0 ? -1 : 8, 3); }
        catch (ArgumentOutOfRangeException e) { return Fold(e.ParamName, x); }
        return -1;
    }

    public static int Restricted(int x)
    {
        string name = x == 0 ? "" : x < 0 ? "cOnTeNt-Length" : "uSer-AGent";
        int result = WebHeaderCollection.IsRestricted(name) ? 1 : 0;
        if (WebHeaderCollection.IsRestricted(name, true)) result |= 2;
        if (WebHeaderCollection.IsRestricted("WWW-authenticate", x < 0)) result |= 4;
        if (WebHeaderCollection.IsRestricted("X-Foo", false)) result |= 8;
        return result ^ x;
    }

    public static int BadHeader(int x)
    {
        try { _ = WebHeaderCollection.IsRestricted(x == 0 ? null : x < 0 ? "a:b" : "a b", x > 0); }
        catch (ArgumentException e) { return Fold(e.ParamName, x); }
        catch (NullReferenceException) { return 421; }
        return -1;
    }

    public static int Schemes(int x)
    {
        string scheme = x == 0 ? "net.tcp" : x < 0 ? "foo+bar" : "HTTPS";
        return UriParser.IsKnownScheme(scheme) ? x : ~x;
    }

    public static int BadScheme(int x)
    {
        try { _ = UriParser.IsKnownScheme(x < 0 ? null : x == 0 ? "" : "bad:"); }
        catch (ArgumentNullException e) { return Fold(e.ParamName, x); }
        catch (ArgumentOutOfRangeException e) { return Fold(e.ParamName, ~x); }
        return -1;
    }
}
