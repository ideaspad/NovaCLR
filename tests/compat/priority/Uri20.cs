#nullable disable
using System;

public static class UriOverloadCases
{
    public static int TryKind(int x)
    {
        string value = x < 0 ? "https://Host.test:443/a b" : x == 0 ? "dir/file" : "?q=1";
        Uri result = null;
        if (!Uri.TryCreate(value, UriKind.RelativeOrAbsolute, out result)) return -1;
        if (result.IsAbsoluteUri != (x < 0) || result.OriginalString != value) return -2;
        int n = result.ToString().Length;
        if (Uri.TryCreate("https://", UriKind.Absolute, out result) || result != null) return -3;
        if (Uri.TryCreate(null, UriKind.Relative, out result) || result != null) return -4;
        if (Uri.TryCreate("https://host/", UriKind.Relative, out result)) return -5;
        try { Uri.TryCreate("abc", (UriKind)99, out result); return -6; }
        catch (ArgumentException) { return x ^ n; }
    }

    public static int TryCombine(int x)
    {
        var b = new Uri("https://Example.test/p/q?old=1#old");
        string value = x < 0 ? "../item?q=1" : x == 0 ? "#section" : "//another.test/path";
        var part = new Uri(value, UriKind.Relative);
        if (!Uri.TryCreate(b, value, out Uri a) || !Uri.TryCreate(b, part, out Uri c) || c != a) return -1;
        if (a != new Uri(b, part) || a.OriginalString != c.OriginalString) return -2;
        int n = a.AbsoluteUri.Length + c.OriginalString.Length;
        if (Uri.TryCreate(null, b, out a) || a != null) return -3;
        if (!Uri.TryCreate(null, "https://host/", out a) || a.Host != "host") return -4;
        if (Uri.TryCreate(part, "child", out c) || c != null) return -5;
        if (Uri.TryCreate(b, (string)null, out c) || c != null) return -6;
        if (Uri.TryCreate(b, (Uri)null, out c) || c != null) return -7;
        return x ^ n;
    }

    public static int WellFormed(int x)
    {
        var k = UriKind.RelativeOrAbsolute;
        string value = x == 0 ? "../a%20b" : x < 0 ? "http://h/a b" : "http://h/雪";
        var u = new Uri(value, k);
        if (u.IsWellFormedOriginalString() != Uri.IsWellFormedUriString(value, k)) return -1;
        if (Uri.IsWellFormedUriString(null, k) || Uri.IsWellFormedUriString("abc%zz", k)) return -2;
        if (Uri.IsWellFormedUriString("frag#x", k) || Uri.IsWellFormedUriString("a b", k)) return -3;
        if (!Uri.IsWellFormedUriString("https://h/a/../x?q=%23#s", UriKind.Absolute)) return -4;
        if (!Uri.IsWellFormedUriString("p/a:b", UriKind.Relative)) return -5;
        return x ^ (u.IsWellFormedOriginalString() ? 1234 : 4321);
    }

    public static int Decode(int x)
    {
        int i = 0;
        string s = x < 0 ? "%41!%Ff" : "雪%zz%41";
        int n = Uri.HexUnescape(s, ref i);
        if (i != (x < 0 ? 3 : 1)) return -1;
        n = n * 31 + Uri.HexUnescape(s, ref i);
        if (Uri.UnescapeDataString("é%20%E9%9B%AA%FF%G") != "é 雪%FF%G") return -2;
        i = -1;
        try { _ = Uri.HexUnescape("x", ref i); return -3; }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName != "index" || i != -1) return -4; }
        return x ^ n;
    }

    public static int SpanEscape(int x)
    {
        string value = x < 0 ? "雪 %?" : x == 0 ? "test" : "x /";
        ReadOnlySpan<char> input = value.AsSpan();
        var chars = new char[64];
        Span<char> buffer = chars.AsSpan(2, 60);
        string escaped = Uri.EscapeDataString(input);
        if (!Uri.TryEscapeDataString(input, buffer, out int written)) return -1;
        if (written != escaped.Length || new string(chars, 2, written) != escaped) return -2;
        if (Uri.UnescapeDataString(escaped.AsSpan()) != value) return -3;
        if (!Uri.TryUnescapeDataString(escaped.AsSpan(), buffer, out int decoded)) return -4;
        if (decoded != value.Length || new string(chars, 2, decoded) != value) return -5;
        if (Uri.TryEscapeDataString(input, chars.AsSpan(0, 1), out written) || written != 0) return -6;
        return x ^ (decoded * 31 + escaped.Length);
    }

    public static int Format(int x)
    {
        var u = new Uri(x < 0 ? "https://example.test/path%20x" : "item/%41", UriKind.RelativeOrAbsolute);
        var dst = new char[64];
        if (!u.TryFormat(dst.AsSpan(1), out int n) || new string(dst, 1, n) != u.ToString()) return -1;
        if (u.TryFormat(dst.AsSpan(2, 1), out int size) || size != 0) return -2;
        return x ^ n;
    }
}
