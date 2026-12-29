using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text;

internal static class Program
{
    private static IEnumerable<(string?, string?)> Inputs()
    {
        foreach (string? s in new string?[] {
            null, "", " ", "relative", "http:", "https:/", "http://", "https:///",
            "http:///path", "http://:80/a", "http://a b", "http://a..b/", "http://.a/",
            "http://a%20b/", "http://u@v@a/", "http://:x@y:z", "http://x:1:2/",
            "http://[abcd]/", "https://[::1", "http://[]", "http://[::1]abc", "http://[::1]:65536",
            "http://[1::2::3]/", "http://[1:2:3:4:5:6:7:8:9]", "http://[gg::]/",
            "http://[2001:db8::1]/", "https://[0:0:0:0:0:0:0:1]:443",
            "https://[2001:0DB8:0000:0000:00AA:0000:0000:0012]:8042/a",
            "http://[::]/", "https://LOCALHOST", "HTTP://EXAMPLE.Test./", "http://127.0.0.1/",
            "http://192.168.2.25:0080", "http://1.2.3.256", "https://127.1/",
            "http://a_b/", "http://-a/", "http://a-/", "https://a.b-1/",
            "http://User:P%40ss@EXAMPLE.test:080/a?x#z", "https://@a/", "http://us er:p@x/",
            "http://x?#", "http://x#?query", "http://x?foo/bar?q=1#one#two",
            " \tHtTpS://MiXeD.test:0443/a b?q=x y#z z \r\n",
            "http://x/汉字/ñ/😀?Ω#日本", "http://x/a\tb\nc\rd",
            "http://x/", "http://x//", "http://x/a///b/../../d", "http://x//a/./b//",
            "http://x/a\\b\\..\\c?q=\\a#\\b", "http://x/..//.././",
            "http://x/a/./b/../c/.", "http://x/a/..", "http://x/a/.../..x",
            "http://x/%2e/%2E%2E/y", "http://x/a%2fb%5Cc/%41%7e%20/%zz/%",
            "http://x/a%3Ab/%3F/%23/%25?%2B=%41%2f#%7E%23",
            "http://x/%c3%a9/%E6%B1%89", "http://x/a%2Fb/%2e%2e/d",
            "http://x/!$&'()*+,;=:@[]^|{}<>\"~\u0060?[]^|{}<>\"~\u0060#[]^|{}<>\"~\u0060",
        })
            yield return (null, s);

        foreach (string scheme in new[] {"http", "HTTPS"})
            foreach (string port in new[] {"", "0", "80", "443", "65535", "00000443",
                                            "65536", "-1", "+1", "123abc", " 80", "99999999999"})
                yield return (null, $"{scheme}://Host.Test:{port}/p?x#y");

        foreach (string host in new[] {"127", "0x7f.1", "0177.000.0.1", "010.020.003.004",
                                       "4294967295", "4294967296", "1.2.3.4.", "1.2.3.4.5",
                                       "_srv.test", "a._srv.test", "_", "-", "test..",
                                       "[1234::abcd:0:0:1]", "[1:2:3:4:5:6:7:8]", "[1:2::]",
                                       "[1:2:3:4:5:6:7]", "[1:2:3:4:5:6:7::]", "[:::]",
                                       new string('a', 63), new string('a', 64)})
            yield return (null, $"https://{host}/a");

        for (int i = 0; i < 256; ++i)
        {
            string escape = "%" + i.ToString("x2");
            yield return (null, $"https://x/a{escape}b?x={escape}#{escape}");
        }

        foreach (string suffix in new[] {"a/%c3%a9/", "%e2%82%ac", "%f0%9f%98%80", "a/%fe%ff",
                                         "p/%2f%5c/%c0%af", "a/<x>?foo+bar&x=1#top", "%2e./%2E/..",
                                         "a/%e6%b1%89/Ω", "a/%3f/..%2F.././x"})
            yield return (null, "https://x/" + suffix);

        foreach (string root in new[] {"http://a.test/b/c/d;p?q#frag", "https://User:p@X.test:8181/",
                                        "https://[::1]/a//b/c%20d?old", "http://127.0.0.1:80/a/b/"})
        {
            foreach (string? part in new string?[] {
                null, "", " ", "#", "#f", "?y", "?y#z", "?", "?#", "./", ".", "../", "..",
                "../../", "../../..", "../../../g", "../../../../g", "g", "./g", "g/", "/g",
                "//Other.Test:80/path", "//[::1]:443/a", "//bad host/x", "//x:65536/", "/./g", "/../g",
                "g.", ".g", "g..", "..g", "./../g", "./g/.", "g/./h", "g/../h", "g;x=1/../y",
                "g?y/./x", "g?y/../x", "g#s/./x", "g#s/../x", "g?one?two#s#t",
                "  ../g x  ", "a%2fb", "%2E%2E/file", "//example.test", "x\\y", "/a//b/../z",
                "汉字/😀?ß#あ", "HTTP://OTHER.test:80/new", "https://X:443/", "https://", "http://bad:port"
            })
                yield return (root, part);
        }
    }

    private static string Encode(string? text) => text is null ? "!" :
        Convert.ToHexString(Encoding.BigEndianUnicode.GetBytes(text));

    private static string Fields(Uri value) => string.Join('\t', value.AbsoluteUri,
        value.Scheme, value.UserInfo, value.Host, value.Port, value.IsDefaultPort,
        value.Authority, value.AbsolutePath, value.Query, value.Fragment, value.PathAndQuery);

    public static void Main(string[] args)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        var assembly = typeof(Uri).Assembly;
        Console.WriteLine($".NET {Environment.Version} {assembly.FullName} MVID {assembly.ManifestModule.ModuleVersionId}");
        using var output = new StreamWriter(args[0], false, new UTF8Encoding(false)) { NewLine = "\n" };
        int total = 0, bad = 0;
        foreach (var (root, text) in Inputs())
        {
            Uri? parent = root is null ? null : new Uri(root, UriKind.Absolute);
            bool ok = parent is null ? Uri.TryCreate(text, UriKind.Absolute, out var parsed)
                                     : Uri.TryCreate(parent, text, out parsed);
            string result;
            try
            {
                var value = parent is null ? new Uri(text!, UriKind.Absolute) : new Uri(parent, text);
                if (ok != (parsed is not null) || (ok && Fields(parsed!) != Fields(value)))
                    throw new InvalidDataException($"TryCreate mismatch for {root} {text}");
                result = (ok ? "OK\t" : "TRY_FALSE\t") + Fields(value);
            }
            catch (Exception error) when (error is UriFormatException or ArgumentNullException)
            {
                if (ok || parsed is not null)
                    throw new InvalidDataException("TryCreate accepted malformed input");
                result = error.GetType().FullName!;
                ++bad;
            }
            output.WriteLine($"{Encode(root)}\t{Encode(text)}\t{result}");
            ++total;
        }
        Console.WriteLine($"System.Uri {total} rows, {bad} failures");
    }
}
