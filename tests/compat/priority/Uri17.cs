#nullable disable
using System;

public static class UriCases
{
    public static int Basic(int x)
    {
        string original = x < 0 ? "https://User:p@ExAmPle.COM:443/a/b/../c?x=y#fragment" :
            "http://example.org:8123/a/./b?q=1#z";
        Uri uri = new Uri(original);
        if (uri.OriginalString != original || !uri.IsAbsoluteUri || uri.IsFile || uri.IsUnc || uri.UserEscaped)
            return -1;
        if (uri.Host != uri.IdnHost || uri.Host != uri.DnsSafeHost || uri.HostNameType != UriHostNameType.Dns)
            return -2;
        if (uri.PathAndQuery != uri.AbsolutePath + uri.Query || uri.LocalPath != uri.AbsolutePath)
            return -3;
        if (uri.ToString() != uri.AbsoluteUri) return -4;
        return x ^ (uri.Port + uri.Scheme.Length * 7 + uri.UserInfo.Length * 13 + uri.Authority.Length * 19
            + uri.PathAndQuery.Length * 31 + uri.Fragment.Length * 43 + (uri.IsDefaultPort ? 127 : 0));
    }

    public static int Merge(int x)
    {
        var origin = new Uri("https://example.com:443/a/b/c?a=b#old", UriKind.Absolute);
        var result = new Uri(origin, x == 0 ? "../d/e?z=42#ok" : x > 0 ? "/new" : "#new");
        var absolute = new Uri(origin, result);
        if (absolute.GetLeftPart(UriPartial.Scheme) != "https://") return -1;
        if (absolute.GetLeftPart(UriPartial.Query) + absolute.Fragment != result.AbsoluteUri) return -2;
        string[] segments = result.Segments;
        string combined = "";
        for (int i = 0; i < segments.Length; ++i) combined += segments[i];
        if (combined != result.AbsolutePath) return -3;
        return result.GetLeftPart(UriPartial.Authority).Length + result.GetLeftPart(UriPartial.Path).Length * 13
            + segments.Length * 37 + absolute.Query.Length;
    }

    public static int Equal(int x)
    {
        var left = new Uri("http://EXAMPLE.com/a/../b?q=a%20b#x");
        var right = new Uri(x == 0 ? "http://user@example.COM:80/b?q=a b#f" : "http://example.com/b?q=c");
        GC.Collect();
        int value = left == right ? 1 : 0;
        if (left != right) value |= 2;
        if (left.Equals(right)) value |= 4;
        if (left.GetHashCode() == new Uri("http://example.com/b?q=a%20b").GetHashCode()) value |= 8;
        if (left == null || right == null) return -1;
        return x ^ value;
    }

    public static int Hosts(int x)
    {
        var value = new Uri(x == 0 ? "https://[::1]/" :
            x > 0 ? "http://127.0.2.1:0/p" : "https://localhost:8443/");
        return value.Host.Length * 31 + value.DnsSafeHost.Length + value.IdnHost.Length
            + (int)value.HostNameType * 100 + value.Port + (value.IsLoopback ? 29 : 0);
    }

    public static int Escape(int x)
    {
        string plain = x == 0 ? "ab-Z~09!" : x > 0 ? "路径/😀 +%" : " /?#&+=\u0000";
        string data = Uri.EscapeDataString(plain);
        if (Uri.UnescapeDataString(data) != plain) return -1;
        if (!Uri.IsHexEncoding("A%fF", 1) || Uri.IsHexEncoding("%xx", 0)) return -2;
        if (Uri.HexEscape((char)255) != "%FF") return -3;
        var uri = new Uri("https://example.com/a%20b/%2F");
        if (uri.LocalPath != "/a b//" || uri.ToString() != "https://example.com/a b/%2F") return -4;
        return x ^ data.Length;
    }

    public static int Scan(int x)
    {
        string scheme = x > 0 ? "A.b-1+" : x == 0 ? "1http" : null;
        char c = x > 0 ? 'b' : x == 0 ? '7' : '!';
        int value = Uri.CheckSchemeName(scheme) ? 100 : 0;
        if (Uri.IsHexDigit(c)) return value + Uri.FromHex(c);
        try { return Uri.FromHex(c); }
        catch (ArgumentException e) { return e.ParamName == "digit" ? 27 : -1; }
    }

    public static int Failures(int x)
    {
        int flags = 0;
        try { _ = new Uri((string)null); }
        catch (ArgumentNullException e) { if (e.ParamName == "uriString") flags |= 1; }
        try { _ = new Uri((Uri)null, "/a"); }
        catch (ArgumentNullException e) { if (e.ParamName == "baseUri") flags |= 2; }
        try { _ = new Uri(x < 0 ? "https://" : "http://example.com:70000"); }
        catch (UriFormatException) { flags |= 4; }
        try { _ = new Uri("https://example.org", UriKind.Relative); }
        catch (UriFormatException) { flags |= 8; }
        try { Uri.HexEscape('\u1234'); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "character") flags |= 16; }
        try { Uri.EscapeDataString(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "stringToEscape") flags |= 32; }
        return x ^ flags;
    }
}
