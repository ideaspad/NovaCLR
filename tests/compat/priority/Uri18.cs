#nullable disable
using System;

public static class UriRelativeCases
{
    public static int Relative(int x)
    {
        string raw = x == 0 ? "" : x < 0 ? "../a b/%7E?q=%20#f" : "/é/%E9%9B%AA";
        Uri value = new Uri(raw, UriKind.Relative);
        Uri other = new Uri(raw, UriKind.RelativeOrAbsolute);
        if (value.IsAbsoluteUri || other.IsAbsoluteUri || value.UserEscaped || value.OriginalString != raw) return -1;
        GC.Collect();
        if (value != other || !value.Equals(other) || value.GetHashCode() != other.GetHashCode()) return -2;
        if (value == new Uri(raw + "#another", UriKind.Relative)) return -3;
        if (value == new Uri("https://example.test/", UriKind.RelativeOrAbsolute)) return -4;
        if (x < 0 && value.ToString() != "../a b/~?q= #f") return -5;
        if (x > 0 && value.ToString() != "/é/雪") return -6;
        return x ^ value.ToString().Length;
    }

    public static int Combine(int x)
    {
        var origin = new Uri("https://e.test:443/p/q?a=b#old", UriKind.RelativeOrAbsolute);
        var relative = new Uri(x == 0 ? "?q=a b" : x > 0 ? "../z/#x" : "//other.test/path", UriKind.Relative);
        var target = new Uri(origin, relative);
        if (!target.IsAbsoluteUri || target != new Uri(origin, relative.OriginalString)) return -1;
        if (target == relative || relative == target) return -2;
        return x ^ (target.AbsoluteUri.Length * 31 + target.Fragment.Length + target.Query.Length * 7);
    }

    public static int Difference(int x)
    {
        var origin = new Uri("https://e.test/a/b/page?q=x");
        var target = new Uri(x == 0 ? "https://e.test/a/f?q=123#z" :
            x > 0 ? "https://e.test/a/b/x:y#f" : "https://e.test/a/b/");
        Uri path = origin.MakeRelativeUri(target);
        if (path.IsAbsoluteUri || new Uri(origin, path) != target) return -1;
        if (x > 0 && path.OriginalString != "./x:y#f") return -2;
        if (x < 0 && path.OriginalString != "./") return -3;
        if (x == 0 && path.OriginalString != "../f?q=123#z") return -4;
        var other = new Uri("https://e.test:8443/a/b/page");
        if (!origin.MakeRelativeUri(other).IsAbsoluteUri || origin.MakeRelativeUri(other) != other) return -5;
        return path.OriginalString.Length ^ x;
    }

    public static int CheckBase(int x)
    {
        var origin = new Uri("https://e.test/a/b/c");
        var relative = new Uri(x == 0 ? "../d" : x > 0 ? "d" : "#q", UriKind.Relative);
        var absolute = new Uri(origin, relative);
        int flags = origin.IsBaseOf(relative) ? 1 : 0;
        if (origin.IsBaseOf(absolute)) flags |= 2;
        if (relative.IsBaseOf(origin)) flags |= 4;
        if (origin.IsBaseOf(new Uri("https://e.test/a/bc/d"))) flags |= 8;
        if (origin.IsBaseOf(new Uri("https://e.test:80/a/b/d"))) flags |= 16;
        return flags ^ x;
    }

    public static int RelativeErrors(int x)
    {
        var r = new Uri("hello", UriKind.Relative);
        int flags = 0;
        try { _ = r.Port; }
        catch (InvalidOperationException) { flags |= 1; }
        try { _ = r.AbsoluteUri; }
        catch (InvalidOperationException) { flags |= 2; }
        try { _ = r.GetLeftPart(UriPartial.Scheme); }
        catch (InvalidOperationException) { flags |= 4; }
        try { _ = new Uri(r, "part"); }
        catch (ArgumentOutOfRangeException ex) { if (ex.ParamName == "baseUri") flags |= 8; }
        try { _ = r.IsBaseOf(null); }
        catch (ArgumentNullException ex) { if (ex.ParamName == "uri") flags |= 16; }
        try { _ = r.MakeRelativeUri(null); }
        catch (ArgumentNullException ex) { if (ex.ParamName == "uri") flags |= 32; }
        try { _ = new Uri("https://e.test/").MakeRelativeUri(r); }
        catch (InvalidOperationException) { flags |= 64; }
        try { _ = new Uri("https://", UriKind.RelativeOrAbsolute); }
        catch (UriFormatException) { flags |= 128; }
        return flags ^ x;
    }
}
