using System;
using System.IO;
using System.Net.Http;
using System.Net.Http.Headers;
using System.Text;
using System.Threading;

public static class HttpContent32Cases
{
    private static int Mix(int n, string value)
    {
        if (value == null) return n ^ 17;
        for (int i = 0; i < value.Length; ++i)
            n = unchecked(n * 31 + value[i]);
        return n ^ 23;
    }

    private static int Read(int h, HttpContent body)
    {
        var type = body.Headers.ContentType;
        if (type != null) h = Mix(Mix(h, type.MediaType), type.CharSet);
        var s = body.ReadAsStream();
        h += (int)s.Length + (s.CanWrite ? 17 : 31);
        for (int c = s.ReadByte(); c != -1; c = s.ReadByte())
            h = unchecked(h * 37 + c);
        return h + (int)body.ReadAsStream(CancellationToken.None).Position;
    }

    public static int EncodedBody(int x)
    {
        var value = x < 0 ? "x\U0001F34E" : "å!";
        var a = new StringContent(value);
        var b = new StringContent(value, Encoding.Unicode);
        var c = new StringContent(value, Encoding.ASCII, "text/plain");
        int h = Read(Read(Read(x, a), b), c);
        var type = new MediaTypeHeaderValue("text/html", "ascii");
        var d = new StringContent(value, type);
        var e = new StringContent(value, Encoding.BigEndianUnicode, type);
        type.MediaType = "text/xml";
        return Read(Read(h, d), e);
    }

    public static int ArrayContent(int x)
    {
        var data = new byte[5];
        data[0] = 11;
        data[1] = (byte)x;
        data[2] = 42;
        data[3] = 19;
        var first = new ByteArrayContent(data);
        var part = new ByteArrayContent(data, 1, 2);
        var memory = new ReadOnlyMemoryContent(new ReadOnlyMemory<byte>(data, 2, 2));
        int h = first.ReadAsStream().ReadByte();
        data[2] = (byte)(x + 5);
        h = Read(Read(Read(h, part), first), memory);
        var dest = new MemoryStream();
        part.CopyTo(dest, null, CancellationToken.None);
        dest.Position = 0;
        return unchecked(h * 31 + dest.ReadByte() * 23 + dest.ReadByte());
    }

    public static int ContentHeaders(int x)
    {
        var response = new HttpResponseMessage();
        var request = new HttpRequestMessage();
        int h = request.Content == null ? 3 : 7;
        h += response.Content.Headers.ContentType == null ? 11 : 13;
        request.Content = new StringContent("body");
        response.Content = request.Content;
        var headers = request.Content.Headers;
        headers.ContentDisposition = new ContentDispositionHeaderValue("inline");
        headers.ContentType = new MediaTypeHeaderValue(x < 0 ? "text/plain" : "image/png");
        headers.ContentLocation = new Uri("https://sample.invalid/path");
        headers.ContentRange = new ContentRangeHeaderValue(3L, 5L);
        var bytes = new byte[16];
        bytes[3] = (byte)x;
        headers.ContentMD5 = bytes;
        var alias = response.Content.Headers;
        h = Mix(Mix(h, alias.ContentType.MediaType), alias.ContentDisposition.DispositionType);
        h = Mix(Mix(h, alias.ContentLocation.AbsolutePath), alias.ContentRange.Unit);
        h += alias.ContentMD5[3] + (alias.Contains("Content-Range") ? 19 : 29);
        headers.Clear();
        return h + (alias.ContentDisposition == null ? 37 : 41);
    }

    public static int ContentLifetime(int x)
    {
        var request = new HttpRequestMessage();
        var body = new ByteArrayContent(new byte[3]);
        var s = body.ReadAsStream();
        request.Content = body;
        request.Content = null;
        int h = s.CanRead ? 31 : 37;
        request.Content = body;
        request.Dispose();
        h += s.CanRead ? 41 : 43;
        try { return h + body.ReadAsStream().ReadByte(); }
        catch (ObjectDisposedException) { h += 47; }
        var text = new StringContent("plain");
        text.Dispose();
        try { return h + text.ReadAsStream().ReadByte(); }
        catch (ObjectDisposedException) { h += 53; }
        try { request.Content = text; }
        catch (ObjectDisposedException) { h += 59; }
        return Mix(h + x, text.Headers.ContentType.CharSet);
    }

    public static int ContentErrors(int x)
    {
        int h = x;
        var data = new byte[4];
        try { return Read(h, new ByteArrayContent(data, x > 0 ? 3 : -1, 2)); }
        catch (ArgumentOutOfRangeException) { h ^= 71; }
        try { return Read(h, new ByteArrayContent(null)); }
        catch (ArgumentNullException) { h ^= 73; }
        try { return Read(h, new StringContent(null, Encoding.UTF8)); }
        catch (ArgumentNullException) { h ^= 79; }
        try { return Read(h, new StringContent("ok", null, "bad type")); }
        catch (FormatException) { h ^= 83; }
        return h;
    }

    public static int MultipartData(int x)
    {
        var group = new MultipartContent();
        var other = new MultipartContent("related");
        var form = new MultipartFormDataContent();
        var boundary = x < 0 ? "part-01" : "group";
        var part = new MultipartContent("mixed", boundary);
        var a = new StringContent("fruit");
        var b = new ByteArrayContent(new byte[2]);
        part.Add(a);
        part.Add(b);
        var s = a.ReadAsStream();
        int h = Mix(Mix(x, group.Headers.ContentType.MediaType), other.Headers.ContentType.MediaType);
        h = Mix(Mix(h, part.Headers.ContentType.MediaType), form.Headers.ContentType.MediaType);
        part.Dispose();
        return h + (s.CanRead ? 23 : 29);
    }

    public static int FormNames(int x)
    {
        var form = new MultipartFormDataContent("boundary");
        var a = new ByteArrayContent(new byte[1]);
        var b = new StringContent("part");
        var c = new ByteArrayContent(new byte[2]);
        form.Add(a);
        form.Add(b, "field");
        form.Add(c, "part", x > 0 ? "one.txt" : "two.bin");
        int h = Mix(Mix(x, a.Headers.ContentDisposition.DispositionType), b.Headers.ContentDisposition.Name);
        var details = c.Headers.ContentDisposition;
        h = Mix(Mix(Mix(h, details.Name), details.FileName), details.FileNameStar);
        try { form.Add(a, " "); }
        catch (ArgumentException) { h += 17; }
        try { form.Add(b, "field", ""); }
        catch (ArgumentException) { h += 31; }
        return h;
    }

    public static int MultipartBytes(int x)
    {
        string bound = x == 0 ? "XYZ" : "fixed";
        var filled = new MultipartFormDataContent(bound);
        var value = new byte[2];
        value[1] = (byte)x;
        filled.Add(new StringContent(x < 0 ? "hello" : "Å"), "item");
        filled.Add(new ByteArrayContent(value), "file", "item.bin");
        var nested = new MultipartContent("mixed", "BBB");
        nested.Add(filled);
        nested.Add(new ByteArrayContent(new byte[1]));
        int h = Read(x, nested);
        int next = Read(h, new MultipartContent("mixed", "XYZ"));
        value[0] = 121;
        var output = new MemoryStream();
        filled.CopyTo(output, null, CancellationToken.None);
        output.Position = 0;
        for (int n = output.ReadByte(); n != -1; n = output.ReadByte())
            next = unchecked(next * 31 + n);
        return next;
    }

    public static int MultipartErrors(int x)
    {
        int h = x;
        try { return Read(h, new MultipartFormDataContent("invalid!")); }
        catch (ArgumentException) { h += 71; }
        try { return Read(h, new MultipartContent("text", "bad ")); }
        catch (ArgumentException) { h += 73; }
        try { return Read(h, new MultipartContent("mixed", null)); }
        catch (ArgumentNullException) { h += 79; }
        var group = new MultipartContent("related", "sample");
        try { group.Add(null); }
        catch (ArgumentNullException) { h += 83; }
        return h;
    }

    public static int HeaderNames(int x)
    {
        var first = new HttpRequestMessage();
        var req = first.Headers;
        req.Host = x > 0 ? "sample.invalid:8080" : "gateway.invalid";
        req.From = x == 0 ? "test" : "example@sample.invalid";
        req.Protocol = "custom";
        int h = Mix(Mix(Mix(x, req.Host), req.From), req.Protocol);
        h += first.Headers.Contains("HOST") ? 17 : 19;
        try { req.Host = "not a host"; }
        catch (FormatException) { h += 31; }
        req.From = "";
        h += req.Contains("From") ? 37 : 41;
        return Mix(h, req.Host);
    }

    public static int ConnectionLists(int x)
    {
        var req = new HttpRequestMessage();
        var resp = new HttpResponseMessage();
        var entries = req.Headers.Connection;
        entries.Add("alpha");
        entries.ParseAdd(x < 0 ? "Beta, Gamma" : "Gamma");
        int h = entries.Count + (entries.IsReadOnly ? 17 : 19);
        h += entries.Contains("ALPHA") ? 23 : 29;
        h += entries.TryParseAdd("bad;name") ? 31 : 37;
        h += entries.TryParseAdd("more") ? 41 : 43;
        var copy = new string[6];
        entries.CopyTo(copy, 1);
        for (int i = 1; i <= entries.Count; ++i) h = Mix(h, copy[i]);
        h += req.Headers.Remove("Connection") ? 47 : 53;
        resp.Headers.Connection.Add("other");
        h += resp.Headers.Connection.Remove("OTHER") ? 59 : 61;
        req.Headers.Trailer.Add("X-Test");
        resp.Headers.Trailer.Add("X-End");
        resp.Headers.Vary.ParseAdd("X-A, X-B");
        resp.Headers.AcceptRanges.Add("bytes");
        h += req.Headers.Trailer.Count + resp.Headers.Trailer.Count * 3;
        h += resp.Headers.Vary.Count * 5 + resp.Headers.AcceptRanges.Count * 7;
        resp.Headers.Vary.Clear();
        return h + entries.Count * 31 + resp.Headers.Vary.Count * 37;
    }

    public static int RequestLists(int x)
    {
        var h = new HttpRequestMessage().Headers;
        var tag = new EntityTagHeaderValue(x < 0 ? "\"neg\"" : "\"pos\"");
        h.IfMatch.Add(tag);
        h.IfNoneMatch.ParseAdd("W/\"abc\"");
        h.Pragma.Add(new NameValueHeaderValue("key", "v"));
        h.TransferEncoding.ParseAdd("gzip, deflate");
        h.Upgrade.Add(new ProductHeaderValue("alpha", "1"));
        h.UserAgent.ParseAdd("test/2");
        h.Via.Add(new ViaHeaderValue("1.1", "sample"));
        h.Warning.ParseAdd("100 node \"sample\"");
        int result = h.IfMatch.Count + h.IfNoneMatch.Count * 3 + h.Pragma.Count * 5;
        result += h.TransferEncoding.Count * 7 + h.Upgrade.Count * 11;
        result += h.UserAgent.Count * 13 + h.Via.Count * 17 + h.Warning.Count * 19;
        result += h.IfMatch.Contains(new EntityTagHeaderValue(tag.Tag)) ? 23 : 29;
        result += h.Upgrade.Remove(new ProductHeaderValue("ALPHA", "1")) ? 31 : 37;
        return result + (h.Contains("Upgrade") ? 41 : 43);
    }

    public static int ResponseLists(int x)
    {
        var h = new HttpResponseMessage().Headers;
        h.Pragma.ParseAdd("no-cache");
        h.ProxyAuthenticate.Add(new AuthenticationHeaderValue("Local"));
        h.WwwAuthenticate.ParseAdd("Example token");
        h.TransferEncoding.Add(new TransferCodingHeaderValue("gzip"));
        h.Upgrade.ParseAdd("other/2");
        h.Server.Add(new ProductInfoHeaderValue("sample", "1"));
        h.Via.ParseAdd("1.1 proxy");
        h.Warning.Add(new WarningHeaderValue(x == 0 ? 111 : 112, "relay", "\"note\""));
        int n = h.Pragma.Count + h.ProxyAuthenticate.Count * 3 + h.WwwAuthenticate.Count * 5;
        n += h.TransferEncoding.Count * 7 + h.Upgrade.Count * 11;
        n += h.Server.Count * 13 + h.Via.Count * 17 + h.Warning.Count * 19;
        var alias = h.Warning;
        h.Clear();
        return n + alias.Count + (h.Contains("Server") ? 23 : 29);
    }
}
