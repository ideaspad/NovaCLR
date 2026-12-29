#nullable disable
using System;

public static class UriBuilderCases
{
    public static int DefaultBuilder(int x)
    {
        var b = new UriBuilder();
        if (b.Scheme != "http" || b.Host != "localhost" || b.Port != -1 || b.Path != "/") return -1;
        if (b.ToString() != "http://localhost/" || b.UserName != "" || b.Password != "") return -2;
        var previous = b.Uri;
        if (b.Port != 80 || b.ToString() != "http://localhost:80/") return -3;
        b.Host = "EXAMPLE.test";
        b.Port = x < 0 ? 8123 : -1;
        b.Scheme = "HTTPS://";
        b.Path = @"docs\go 雪?#%2f";
        b.Fragment = "page";
        b.Query = "?q=test";
        b.UserName = "user";
        b.Password = "q:t";
        if (b.Path != "docs/go%20%E9%9B%AA%3F%23%2f" || b.Fragment != "#page" || b.Query != "?q=test") return -4;
        GC.Collect();
        var changed = b.Uri;
        if (previous.Host != "localhost" || changed.Host != "example.test" || b.Host != changed.Host) return -5;
        if (changed.UserInfo != "user:q:t" || b.Password != "q:t" || b.UserName != "user") return -6;
        return x ^ changed.Port ^ changed.AbsoluteUri.Length;
    }

    public static int Constructors(int x)
    {
        var first = new UriBuilder("example.test/dir?x#old");
        var same = new UriBuilder(new Uri("http://example.test/dir?x#new"));
        if (!first.Equals(same) || first.GetHashCode() != same.GetHashCode()) return -1;
        if (new UriBuilder("http", "HOST").ToString() != "http://HOST/") return -2;
        if (new UriBuilder("https", "::1", 8080).Host != "[::1]") return -3;
        if (new UriBuilder("http", "h", 80, "p").Uri.AbsolutePath != "/p") return -4;
        var b = new UriBuilder("https", "example.test", 443, "/d", x < 0 ? "#aaa" : "?q=5#z");
        if (b.Fragment != (x < 0 ? "#aaa" : "#z") || b.Query != (x < 0 ? "" : "?q=5")) return -5;
        var old = b.Uri;
        b.Query = null;
        b.Fragment = null;
        b.Path = null;
        if (b.Uri.AbsoluteUri != "https://example.test/" || old == b.Uri) return -6;
        return x ^ old.AbsoluteUri.Length;
    }

    public static int Errors(int x)
    {
        int flags = 0;
        var b = new UriBuilder();
        try { b.Port = x > 0 ? 65536 : -2; }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "value") flags |= 1; }
        try { b.Scheme = "1http"; }
        catch (ArgumentException e) { if (e.ParamName == "value") flags |= 2; }
        try { _ = new UriBuilder("http", "h", -1, "/", "q=1"); }
        catch (ArgumentException e) { if (e.ParamName == "extraValue") flags |= 4; }
        try { _ = new UriBuilder((Uri)null); }
        catch (ArgumentNullException e) { if (e.ParamName == "uri") flags |= 8; }
        try { _ = new UriBuilder(new Uri("page", UriKind.Relative)); }
        catch (InvalidOperationException) { flags |= 16; }
        try { b.Password = "x"; _ = b.ToString(); }
        catch (UriFormatException) { flags |= 32; }
        if (b.Port != -1 || b.Scheme != "http") return -1;
        return flags ^ x;
    }

    public static int Components(int x)
    {
        var u = new Uri("https://user:p@H:443/dir/a%20b?x=%26#f");
        if (u.GetComponents(UriComponents.StrongAuthority, UriFormat.UriEscaped) != "user:p@h:443") return -1;
        if (u.GetComponents(UriComponents.Path, UriFormat.Unescaped) != "dir/a b") return -2;
        if (u.GetComponents(UriComponents.Query | UriComponents.KeepDelimiter, UriFormat.SafeUnescaped) != "?x=%26") return -3;
        if (u.GetComponents(UriComponents.HttpRequestUrl, UriFormat.UriEscaped) != "https://h/dir/a%20b?x=%26") return -4;
        var second = new Uri(x < 0 ? "https://h/DIR/a%20b" : "https://h/dir/c");
        int a = Uri.Compare(u, second, UriComponents.Path, UriFormat.UriEscaped, StringComparison.Ordinal);
        int b = Uri.Compare(u, second, UriComponents.Path, UriFormat.UriEscaped, StringComparison.OrdinalIgnoreCase);
        return x ^ (a * 31 + b);
    }

    public static int HostClasses(int x)
    {
        int sum = (int)Uri.CheckHostName(x < 0 ? "::1" : "127.1");
        if (Uri.CheckHostName(null) != UriHostNameType.Unknown || Uri.CheckHostName("bad host") != UriHostNameType.Unknown) return -1;
        if (Uri.CheckHostName("foo_bar.test") != UriHostNameType.Dns || Uri.CheckHostName("-bad") != UriHostNameType.Unknown) return -2;
        if (Uri.CheckHostName("255.255.255.256") != UriHostNameType.Dns) return -3;
        return x ^ sum;
    }
}
