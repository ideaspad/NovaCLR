using System;
using System.Net;
using System.Net.Http;
using System.Net.Http.Headers;

public static class Optionals32Cases
{
    static int Mix(int seed, string value)
    {
        if (value == null) return seed ^ 37;
        for (int i = 0; i < value.Length; i++) seed = seed * 31 + value[i];
        return seed;
    }

    public static int Allow(int x)
    {
        var h = new ByteArrayContent(new byte[0]).Headers;
        var a = h.Allow;
        a.Add("GET");
        h.Allow.Add("POST");
        int result = (a.IsReadOnly ? 5 : 3) + (a.Contains("get") ? 10 : 20);
        if (x == 0) a.Clear();
        if (x < 0) a.Remove("GET");
        return result + h.Allow.Count;
    }

    public static int ContentEncoding(int x)
    {
        var content = new ByteArrayContent(new byte[1]);
        var enc = content.Headers.ContentEncoding;
        enc.Add("gzip");
        if (x > 0) enc.Add("br");
        string[] values = new string[3];
        enc.CopyTo(values, 1);
        int result = Mix(Mix(x, values[1]), values[2]);
        if (x == 0) content.Headers.Clear();
        return result + enc.Count;
    }

    public static int Languages(int x)
    {
        var h = new StringContent("sample").Headers;
        var languages = h.ContentLanguage;
        languages.Add("en");
        languages.Add("de");
        int result = h.Contains("Content-Language") ? 10 : 2;
        if (x < 0) h.Remove("Content-Language");
        if (x > 0) languages.Remove("DE");
        return languages.Count + result;
    }

    public static int BadToken(int x)
    {
        var h = new ByteArrayContent(new byte[0]).Headers;
        try
        {
            h.ContentEncoding.Add(x == 0 ? null : x < 0 ? "bad value" : "");
            return 3;
        }
        catch (FormatException) { return 7; }
        catch (ArgumentException e) { return Mix(x, e.ParamName); }
    }

    public static int Connection(int x)
    {
        var h = new HttpRequestMessage().Headers;
        bool? init = h.ConnectionClose;
        h.ConnectionClose = x != 0;
        bool? after = h.ConnectionClose;
        return (init.HasValue ? 1 : 2) + (after.HasValue ? 6 : 8) +
            (after.GetValueOrDefault() ? 40 : 50) + h.Connection.Count * 100;
    }

    public static int ResponseClose(int x)
    {
        var h = new HttpResponseMessage().Headers;
        h.Connection.Add("Close");
        bool? first = h.ConnectionClose;
        h.ConnectionClose = x < 0;
        bool? after = h.ConnectionClose;
        return (first.GetValueOrDefault() ? 13 : 1) + (after.Value ? 70 : 80) + h.Connection.Count;
    }

    public static int Chunked(int x)
    {
        var h = new HttpResponseMessage().Headers;
        h.TransferEncodingChunked = x <= 0;
        bool? a = h.TransferEncodingChunked;
        int result = h.TransferEncoding.Count;
        h.Clear();
        bool? b = h.TransferEncodingChunked;
        return result + (a.GetValueOrDefault() ? 3 : 6) + (b.HasValue ? 70 : 80);
    }

    public static int SendChunked(int x)
    {
        var h = new HttpRequestMessage().Headers;
        h.TransferEncoding.ParseAdd("chunked");
        bool? before = h.TransferEncodingChunked;
        h.TransferEncodingChunked = x == 0;
        bool? after = h.TransferEncodingChunked;
        return (before.GetValueOrDefault() ? 5 : 7) + h.TransferEncoding.Count * 10 + (after.Value ? 200 : 400);
    }

    public static int Continue(int x)
    {
        var h = new HttpRequestMessage().Headers;
        h.ExpectContinue = x > 0;
        bool? test = h.ExpectContinue;
        return (test.HasValue ? 2 : 1) + (test.GetValueOrDefault() ? 4 : 8) + h.Expect.Count * 10;
    }

    public static int Constants(int x)
    {
        int result = HttpVersion.Unknown.Major * 100 + HttpVersion.Unknown.Minor;
        result = result * 31 + HttpVersion.Version10.Major + HttpVersion.Version11.Minor;
        return Mix(Mix(x + result, HttpVersion.Version20.ToString()), HttpVersion.Version30.ToString());
    }

    public static int RequestVersion(int x)
    {
        var message = new HttpRequestMessage();
        int h = Mix(x, message.Version.ToString());
        message.Version = x == 0 ? HttpVersion.Version20 : new Version(4, 7);
        return h * 7 + message.Version.Major * 10 + message.Version.Minor;
    }

    public static int ReplyVersion(int x)
    {
        var response = new HttpResponseMessage();
        int result = Mix(x, response.Version.ToString());
        response.Version = x < 0 ? new Version(1, 2, 7) : HttpVersion.Version30;
        return Mix(result, response.Version.ToString());
    }

    public static int VersionReject(int x)
    {
        try
        {
            if (x > 0) new HttpRequestMessage().Version = null;
            else new HttpResponseMessage().Version = null;
            return 0;
        }
        catch (ArgumentNullException e) { return Mix(x, e.ParamName); }
    }

    public static int ClearFlag(int x)
    {
        var h = new HttpRequestMessage().Headers;
        h.ConnectionClose = x < 0;
        h.ConnectionClose = null;
        bool? after = h.ConnectionClose;
        return h.Connection.Count + (after.HasValue ? 4 : 8);
    }

    public static int Values(int x)
    {
        var h = new HttpRequestMessage().Headers;
        h.Add("X-Probe", new string[] { "one", x < 0 ? "two" : "three" });
        h.Add("x-probe", "four");
        return Mix(x, string.Join("|", h.GetValues("X-PROBE")));
    }

    public static int ValuesTry(int x)
    {
        var h = new HttpResponseMessage().Headers;
        bool ok = h.TryAddWithoutValidation(x > 0 ? "bad name" : "X-Probe", new string[] { "left", null, "right" });
        if (!h.TryGetValues("X-Probe", out var values)) return (values == null ? 5 : 6) + (ok ? 10 : 20);
        return Mix(ok ? 0 : 1, string.Join(',', values));
    }

    public static int ValuesMissing(int x)
    {
        var h = new HttpResponseMessage().Headers;
        try { return Mix(x, string.Join(".", h.GetValues("X-Unused"))); }
        catch (InvalidOperationException) { return 2 + x; }
    }

    public static int ValuesTyped(int x)
    {
        var h = new HttpRequestMessage().Headers;
        h.Host = "example.invalid";
        h.AcceptLanguage.ParseAdd("fr, en");
        h.Connection.Add("upgrade");
        if (x < 0) h.ConnectionClose = true;
        int result = Mix(x, string.Join(",", h.GetValues("host")));
        result = Mix(result, string.Join("+", h.GetValues("Accept-Language")));
        return Mix(result, string.Join(" ", h.GetValues("connection")));
    }

    public static int ValuesCopy(int x)
    {
        var h = new HttpResponseMessage().Headers;
        h.Add("X-Demo", "A");
        h.Add("X-Demo", "B");
        var values = h.GetValues("X-Demo");
        h.Remove("X-Demo");
        h.Add("X-New", values);
        return Mix(x, string.Join("-", h.GetValues("X-New")));
    }

    public static int ValuesNull(int x)
    {
        var h = new HttpResponseMessage().Headers;
        try
        {
            if (x == 0) h.Add("X-Demo", (string[])null);
            else h.TryAddWithoutValidation("X-Demo", (string[])null);
            return x;
        }
        catch (ArgumentNullException ex) { return Mix(99, ex.ParamName); }
    }

    public static int ValuesJoin(int x)
    {
        var a = new string[] { "first", null, x < 0 ? "last" : "after" };
        int result = Mix(x, string.Join<string>(':', a));
        result = Mix(result, string.Join<string>("|", a));
        var h = new HttpRequestMessage().Headers;
        h.Add("X-List", a);
        result = Mix(result, string.Concat<string>(a));
        return Mix(result, string.Concat(h.GetValues("X-List")));
    }

    public static int Forwards(int x)
    {
        var h = new HttpRequestMessage().Headers;
        int result = h.MaxForwards.GetValueOrDefault(-1);
        h.MaxForwards = x < 0 ? 0 : x;
        result = Mix(result, string.Join("", h.GetValues("Max-Forwards")));
        result = result * 31 + h.MaxForwards.Value;
        h.MaxForwards = null;
        return result * 31 + (h.Contains("Max-Forwards") ? 1 : 2);
    }

    public static int ForwardsNegative(int x)
    {
        var h = new HttpRequestMessage().Headers;
        h.MaxForwards = 3;
        try { h.MaxForwards = x < 0 ? x : -7; return h.MaxForwards.GetValueOrDefault(); }
        catch (ArgumentOutOfRangeException ex) { return Mix(h.MaxForwards.Value, ex.ParamName); }
    }

    public static int Media(int x)
    {
        var media = MediaTypeHeaderValue.Parse("text/plain; charset=us-ascii; format=flowed");
        var h = new ByteArrayContent(new byte[0]).Headers;
        h.ContentType = media;
        int result = Mix(x, string.Join("|", h.GetValues("Content-Type")));
        media.CharSet = x < 0 ? "utf-8" : null;
        return Mix(result, media.ToString());
    }

    public static int Coding(int x)
    {
        var h = new HttpResponseMessage().Headers;
        var encoding = TransferCodingHeaderValue.Parse("example ; a=b; lang=\"en\"");
        h.TransferEncoding.Add(encoding);
        if (x > 0) h.TransferEncodingChunked = true;
        return Mix(Mix(x, encoding.ToString()), string.Join("|", h.GetValues("Transfer-Encoding")));
    }

    public static int Disposition(int x)
    {
        var h = new ByteArrayContent(new byte[0]).Headers;
        var file = new ContentDispositionHeaderValue("form-data");
        h.ContentDisposition = file;
        file.Name = "doc";
        file.FileName = x > 0 ? "foo bar.txt" : "bar.txt";
        file.FileNameStar = "foo.txt";
        int result = Mix(x, string.Join("", h.GetValues("Content-Disposition")));
        file.Name = null;
        return Mix(result, file.ToString());
    }

    public static int DispositionParsed(int x)
    {
        var file = ContentDispositionHeaderValue.Parse("attachment; filename=foo.txt; size=12; name=doc");
        int result = Mix(x, file.ToString());
        file.FileName = x > 0 ? "two words.txt" : null;
        file.Name = "item";
        return Mix(result, file.ToString());
    }

    public static int ForwardsRemove(int x)
    {
        var h = new HttpRequestMessage().Headers;
        h.MaxForwards = x;
        int result = Mix(h.MaxForwards.Value, string.Join("", h.GetValues("Max-Forwards")));
        h.Remove("Max-Forwards");
        return result + (h.MaxForwards.HasValue ? 1 : 2);
    }
}
