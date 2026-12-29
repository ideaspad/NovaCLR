#nullable disable
using System;

public static class Entry
{
    private static int HashText(string s)
    {
        if (s == null) return -1;
        unchecked
        {
            int h = 17;
            for (int i = 0; i < s.Length; ++i)
                h = h * 31 + s[i];
            return h;
        }
    }

    public static int HttpParts(int x)
    {
        string raw = x == 0 ? "http://Example.COM/a/b/../c?k=1&v=2#frag"
            : x == 1 ? "https://example.org:8443/path/to/item?q=hello#sec"
            : x == -1 ? "https://EXAMPLE.NET:443/default-port?x=1"
            : x > 0 ? "http://example.com:80"
            : "http://example.com:8080/x/./y/z#onlyfrag";
        Uri u = new Uri(raw);
        if (!u.IsAbsoluteUri || u.IsFile || u.IsUnc) return -1;
        if (u.OriginalString != raw) return -2;
        if (u.ToString().Length == 0 || u.AbsoluteUri.Length == 0) return -3;
        int acc = u.Port;
        acc = unchecked(acc * 31 + (u.IsDefaultPort ? 1 : 0));
        acc = unchecked(acc * 31 + HashText(u.Scheme));
        acc = unchecked(acc * 31 + HashText(u.Host));
        acc = unchecked(acc * 31 + HashText(u.AbsolutePath));
        acc = unchecked(acc * 31 + HashText(u.Query));
        acc = unchecked(acc * 31 + HashText(u.Fragment));
        acc = unchecked(acc * 31 + HashText(u.AbsoluteUri));
        acc = unchecked(acc * 31 + HashText(u.ToString()));
        return acc ^ x;
    }

    public static int FileAndUnc(int x)
    {
        string raw = x == 0 ? "file:///C:/dir/sub/file.txt"
            : x == 1 ? "file://fileserver/share/docs/readme.md"
            : x == -1 ? "file:///c:/a%20b/c.txt?q=1#h"
            : x > 0 ? "file://HOST.TEST/public/x/../y.bin"
            : "file:///D:/root/";
        Uri u = new Uri(raw, UriKind.Absolute);
        if (!u.IsAbsoluteUri || !u.IsFile || !u.IsDefaultPort) return -1;
        if (u.Scheme != "file" || u.Port != -1) return -2;
        int acc = u.IsUnc ? 1 : 0;
        acc = unchecked(acc * 31 + HashText(u.Host));
        acc = unchecked(acc * 31 + HashText(u.AbsolutePath));
        acc = unchecked(acc * 31 + HashText(u.Query));
        acc = unchecked(acc * 31 + HashText(u.Fragment));
        acc = unchecked(acc * 31 + HashText(u.AbsoluteUri));
        acc = unchecked(acc * 31 + HashText(u.OriginalString));
        return acc ^ x;
    }

    public static int RelativeAndTryCreate(int x)
    {
        string relRaw = x == 0 ? "a/b?x=1#f"
            : x > 0 ? "../dir/item"
            : "";
        Uri r1 = new Uri(relRaw, UriKind.Relative);
        Uri r2 = new Uri(relRaw, UriKind.RelativeOrAbsolute);
        if (r1.IsAbsoluteUri || r2.IsAbsoluteUri) return -1;
        if (r1.OriginalString != relRaw || r2.OriginalString != relRaw) return -2;
        if (r1 != r2 || !r1.Equals(r2)) return -3;

        string tryRaw = x == 0 ? "https://example.com:443/v1/items?a=b#top"
            : x == 1 ? "sub/page?k=v#h"
            : x == -1 ? "http://host.test:9090/"
            : x > 0 ? "file:///C:/tmp/a.txt"
            : "../up";
        UriKind kind = x == 0 ? UriKind.Absolute
            : x == 1 ? UriKind.Relative
            : UriKind.RelativeOrAbsolute;
        Uri created = null;
        if (!Uri.TryCreate(tryRaw, kind, out created) || created == null) return -4;
        int acc = created.IsAbsoluteUri ? 1 : 0;
        acc = unchecked(acc * 31 + HashText(created.OriginalString));
        acc = unchecked(acc * 31 + HashText(created.ToString()));
        if (created.IsAbsoluteUri)
        {
            acc = unchecked(acc * 31 + created.Port);
            acc = unchecked(acc * 31 + HashText(created.Scheme));
            acc = unchecked(acc * 31 + HashText(created.Host));
            acc = unchecked(acc * 31 + HashText(created.AbsolutePath));
            acc = unchecked(acc * 31 + HashText(created.Query));
            acc = unchecked(acc * 31 + HashText(created.Fragment));
        }

        // Negative TryCreate checks must return false and clear out parameter
        Uri bad = created;
        if (Uri.TryCreate(null, UriKind.RelativeOrAbsolute, out bad) || bad != null) return -5;
        bad = created;
        if (Uri.TryCreate("https://", UriKind.Absolute, out bad) || bad != null) return -6;
        bad = created;
        if (Uri.TryCreate("://bad", UriKind.Absolute, out bad) || bad != null) return -7;
        bad = created;
        if (Uri.TryCreate("http://host:99999", UriKind.Absolute, out bad) || bad != null) return -8;
        bad = created;
        if (Uri.TryCreate("https://example.com/", UriKind.Relative, out bad) || bad != null) return -9;
        bad = created;
        if (Uri.TryCreate("just/relative", UriKind.Absolute, out bad) || bad != null) return -10;
        return acc ^ x;
    }

    public static int EqualityAndGc(int x)
    {
        Uri a = new Uri("HTTP://EXAMPLE.COM:80/a/../b?q=1#frag1");
        Uri b = new Uri(x == 0 ? "http://example.com/b?q=1#frag2"
            : x == 1 ? "http://example.com:8080/b?q=1#frag2"
            : x == -1 ? "http://example.com/b?q=2#frag1"
            : "https://example.com/b?q=1");
        object[] junk = new object[] { new object(), new object() };
        if (junk.Length != 2) return -9;
        GC.Collect();

        int flags = 0;
        if (a == b) flags |= 1;
        if (a != b) flags |= 2;
        if (a.Equals(b)) flags |= 4;
        if (a.Equals((object)b)) flags |= 8;
        if (object.Equals(a, b)) flags |= 16;
        if (a.Equals((object)"http://example.com/b?q=1#other")) flags |= 32;
        if (a.Equals((Uri)null) || a.Equals((object)null)) return -1;
        if (a == null || null == a) return -2;
        Uri n1 = null;
        Uri n2 = null;
        if (!(n1 == n2) || (n1 != n2)) return -3;
        if (a == b && a.GetHashCode() != b.GetHashCode()) return -4;

        Uri rel1 = new Uri("p/q#a", UriKind.Relative);
        Uri rel2 = new Uri("p/q#a", UriKind.Relative);
        Uri rel3 = new Uri("p/q#b", UriKind.Relative);
        GC.Collect();
        if (rel1 != rel2 || !rel1.Equals(rel2) || rel1.GetHashCode() != rel2.GetHashCode()) return -5;
        if (rel1 == rel3 || rel1.Equals(rel3)) return -6;
        if (a == rel1 || rel1 == a) return -7;
        if (a.Host != "example.com" || a.Port != 80 || a.AbsolutePath != "/b") return -8;
        return flags ^ x;
    }

    public static int ExceptionsAndUnwind(int x)
    {
        int flags = 0;
        try { _ = new Uri((string)null); }
        catch (ArgumentNullException e) { if (e.ParamName == "uriString") flags |= 1; }

        try { _ = new Uri((string)null, UriKind.Absolute); }
        catch (ArgumentNullException e) { if (e.ParamName == "uriString") flags |= 2; }

        try { _ = new Uri(x < 0 ? "https://" : x == 0 ? "://bad" : "http://example.com:99999"); }
        catch (UriFormatException) { flags |= 4; }

        try { _ = new Uri("https://example.com/", UriKind.Relative); }
        catch (UriFormatException) { flags |= 8; }

        try { _ = new Uri("rel/only", UriKind.Absolute); }
        catch (UriFormatException) { flags |= 16; }

        try { _ = new Uri("abc", (UriKind)99); }
        catch (ArgumentException) { flags |= 32; }

        try { Uri tmp; _ = Uri.TryCreate("abc", (UriKind)99, out tmp); }
        catch (ArgumentException) { flags |= 64; }

        Uri rel = new Uri("rel/path?q=1#f", UriKind.Relative);
        try { _ = rel.Scheme; } catch (InvalidOperationException) { flags |= 128; }
        try { _ = rel.Host; } catch (InvalidOperationException) { flags |= 256; }
        try { _ = rel.Port; } catch (InvalidOperationException) { flags |= 512; }
        try { _ = rel.AbsolutePath; } catch (InvalidOperationException) { flags |= 1024; }
        try { _ = rel.Query; } catch (InvalidOperationException) { flags |= 2048; }
        try { _ = rel.Fragment; } catch (InvalidOperationException) { flags |= 4096; }
        try { _ = rel.IsDefaultPort; } catch (InvalidOperationException) { flags |= 8192; }
        try { _ = rel.AbsoluteUri; } catch (InvalidOperationException) { flags |= 16384; }
        try { _ = rel.IsFile; } catch (InvalidOperationException) { flags |= 32768; }
        try { _ = rel.IsUnc; } catch (InvalidOperationException) { flags |= 65536; }

        // Recovery inside the same execution after exception unwinds
        Uri ok = new Uri("https://recover.test:8443/ok?r=1#done");
        if (ok.Scheme != "https" || ok.Host != "recover.test" || ok.Port != 8443 || ok.IsDefaultPort)
            return -1;
        return flags ^ x;
    }

    public static int Control(int x)
    {
        return unchecked((x ^ 0x5A3C) + 7);
    }

    public static void Main()
    {
        int[] inputs = new int[] { 0, 1, -1, -2147483648, 2147483647 };
        string[] names = new string[]
        {
            "HttpParts", "FileAndUnc", "RelativeAndTryCreate",
            "EqualityAndGc", "ExceptionsAndUnwind", "Control"
        };
        Func<int, int>[] funcs = new Func<int, int>[]
        {
            HttpParts, FileAndUnc, RelativeAndTryCreate,
            EqualityAndGc, ExceptionsAndUnwind, Control
        };
        for (int i = 0; i < names.Length; ++i)
        {
            Console.Write("Entry\t" + names[i]);
            for (int j = 0; j < inputs.Length; ++j)
                Console.Write("\t" + funcs[i](inputs[j]));
            Console.WriteLine();
        }
    }
}
