using System;
using System.Net;
using System.Net.Http;
using System.Net.Http.Headers;

public static class Http32Cases
{
    private static int Mix(int n, string value)
    {
        if (value == null) return n ^ 17;
        for (int i = 0; i < value.Length; ++i)
            n = unchecked(n * 31 + value[i]);
        return n ^ 23;
    }

    public static int CookieFields(int x)
    {
        var a = new Cookie(x < 0 ? "orange" : "pear", "fruit");
        var b = new Cookie("round", x == 1 ? null : "circle", "/shapes");
        var c = new Cookie("tone", "blue", "/", "sample.invalid");
        int h = Mix(Mix(Mix(Mix(x, a.Name), a.Value), b.Value), b.Path);
        c.Name = x < 0 ? "tone2" : "shade";
        h = Mix(Mix(Mix(h, c.Name), c.Domain), c.Path);
        c.Port = x == 0 ? "" : "\"80, 8080\"";
        c.CommentUri = new Uri("https://sample.invalid/info");
        return Mix(Mix(h, c.Port), c.CommentUri.AbsolutePath) + c.Version;
    }

    public static int CookieItems(int x)
    {
        var set = new CookieCollection();
        var other = new CookieCollection();
        var item = new Cookie("first", "one", "/sub");
        set.Add(item);
        other.Add(new Cookie("SECOND", "two"));
        other.Add(new Cookie("FIRST", "replace", "/sub"));
        set.Add(other);
        var alias = set["second"];
        alias.Value = x < 0 ? "updated" : "value";
        int h = Mix(Mix(Mix(x, set[0].Value), set[1].Value), other[0].Value);
        h += set.Count * 11 + (set.IsReadOnly ? 23 : 17) + (set.IsSynchronized ? 31 : 43);
        h += set.Contains(item) ? 47 : 53;
        h += set.Remove(x == 0 ? alias : item) ? 59 : 61;
        h = Mix(h + set.Count, set[0].Name);
        set.Clear();
        return h + set.Count + (set["absent"] == null ? 89 : 97);
    }

    public static int CookieErrors(int x)
    {
        int h = x;
        var item = new Cookie("name", "value");
        try { item.Port = x == 0 ? "\"65536\"" : "8080"; }
        catch (CookieException) { h += 37; }
        try { item.Name = x > 0 ? "bad,name" : "$invalid"; }
        catch (CookieException) { h += 41; }
        var items = new CookieCollection();
        try { return Mix(h, items[x == 0 ? -1 : 1].Value); }
        catch (ArgumentOutOfRangeException) { return Mix(h, item.Name); }
    }

    public static int Requests(int x)
    {
        var first = new HttpRequestMessage();
        var second = new HttpRequestMessage(HttpMethod.Get, x == 0 ? "p/items" : "https://sample.invalid/a");
        var third = new HttpRequestMessage(HttpMethod.Post, new Uri("https://sample.invalid/b"));
        int h = Mix(Mix(x, first.Method.Method), third.RequestUri.AbsolutePath);
        first.Method = third.Method;
        first.RequestUri = second.RequestUri;
        first.VersionPolicy = x < 0 ? HttpVersionPolicy.RequestVersionExact : HttpVersionPolicy.RequestVersionOrHigher;
        h = Mix(Mix(h, first.Method.Method), first.RequestUri.OriginalString);
        return h + 7 * (int)first.VersionPolicy + (int)second.VersionPolicy;
    }

    public static int Responses(int x)
    {
        var message = new HttpResponseMessage(x < 0 ? HttpStatusCode.NotFound : HttpStatusCode.Created);
        int h = Mix(x, message.ReasonPhrase) + (message.IsSuccessStatusCode ? 17 : 19);
        message.StatusCode = HttpStatusCode.Accepted;
        message.RequestMessage = new HttpRequestMessage(HttpMethod.Put, "items");
        h = Mix(Mix(h, message.RequestMessage.Method.Method), message.ReasonPhrase);
        return h + (int)message.EnsureSuccessStatusCode().StatusCode;
    }

    public static int MessageErrors(int x)
    {
        var response = new HttpResponseMessage(HttpStatusCode.BadRequest);
        int h = x;
        try { response.EnsureSuccessStatusCode(); }
        catch (HttpRequestException) { h += 71; }
        try { response.StatusCode = (HttpStatusCode)(x < 0 ? -1 : 1000); }
        catch (ArgumentOutOfRangeException) { h += 73; }
        var request = new HttpRequestMessage();
        response.Dispose();
        request.Dispose();
        try { request.Method = HttpMethod.Post; }
        catch (ObjectDisposedException) { h += 79; }
        try { response.RequestMessage = request; }
        catch (ObjectDisposedException) { h += 83; }
        return h + (int)response.StatusCode;
    }

    public static int HeaderStores(int x)
    {
        var request = new HttpRequestMessage();
        var response = new HttpResponseMessage();
        var headers = request.Headers;
        headers.Add("X-Colour", x > 0 ? "red" : "blue");
        headers.Add("x-colour", "green");
        int h = request.Headers.Contains("X-COLOUR") ? 17 : 23;
        h += headers.TryAddWithoutValidation("bad name", "n") ? 29 : 31;
        response.Headers.Add("X-Colour", "first");
        response.TrailingHeaders.Add("X-Shape", "circle");
        h += response.Headers.Contains("X-Shape") ? 37 : 41;
        h += response.TrailingHeaders.Contains("X-Shape") ? 43 : 47;
        h += headers.Remove("X-Colour") ? 53 : 59;
        h += headers.Remove("X-Colour") ? 61 : 67;
        headers.TryAddWithoutValidation("X-Shape", "square");
        headers.Clear();
        return h + (headers.Contains("X-Shape") ? 71 : 73) + x;
    }

    public static int ProductInfo(int x)
    {
        var original = new ProductHeaderValue("test", "1.0");
        var a = new ProductInfoHeaderValue(original);
        var b = new ProductInfoHeaderValue("other", x > 0 ? "2" : null);
        var c = new ProductInfoHeaderValue("(note)");
        int h = Mix(Mix(x, a.Product.Name), b.Product.Version);
        h = Mix(h, c.Comment);
        var parsed = ProductInfoHeaderValue.Parse(x == 0 ? "(extra)" : "widget/2");
        h = Mix(h, parsed.Comment);
        if (parsed.Product != null) h = Mix(h, parsed.Product.Name);
        return Mix(h, ProductHeaderValue.Parse("alpha/3").Version);
    }

    public static int ViaAndWarning(int x)
    {
        var a = new ViaHeaderValue("1.1", "proxy.invalid");
        var b = new ViaHeaderValue("2", "gateway", "HTTP");
        var c = new ViaHeaderValue("1.0", "edge", "HTTP", "(note)");
        int h = Mix(Mix(Mix(x, a.ReceivedBy), b.ProtocolName), c.Comment);
        var via = ViaHeaderValue.Parse(x > 0 ? "1.1 proxy" : "HTTP/2 node (test)");
        h = Mix(Mix(Mix(h, via.ProtocolName), via.ProtocolVersion), via.Comment);
        var warning = new WarningHeaderValue(x < 0 ? 110 : 199, "example.invalid", "\"test\"");
        var second = WarningHeaderValue.Parse("214 proxy \"sample\"");
        return Mix(Mix(h + warning.Code + second.Code, warning.Agent), second.Text);
    }

    public static int HeaderTokens(int x)
    {
        var plain = new EntityTagHeaderValue("\"one\"");
        var tagged = new EntityTagHeaderValue("\"two\"", x > 0);
        var weak = EntityTagHeaderValue.Parse(x == 0 ? "\"tag\"" : "W/\"tag\"");
        int h = Mix(Mix(x, plain.Tag), EntityTagHeaderValue.Any.Tag);
        h += (tagged.IsWeak ? 17 : 19) + (weak.IsWeak ? 23 : 29);
        var coding = new TransferCodingHeaderValue(x < 0 ? "gzip" : "chunked");
        var custom = TransferCodingHeaderValue.Parse("deflate");
        h = Mix(Mix(h, coding.Value), custom.Value);
        h = Mix(h, AuthenticationHeaderValue.Parse("Example data").Scheme);
        return Mix(h, NameValueHeaderValue.Parse("key = \"a b\"").Value);
    }

    public static int ContentFields(int x)
    {
        var first = new MediaTypeHeaderValue("text/plain");
        var second = new MediaTypeHeaderValue("text/xml", "utf-8");
        int h = Mix(Mix(x, first.CharSet), second.CharSet);
        first.MediaType = x > 0 ? "image/png" : "text/plain";
        first.CharSet = "ascii";
        h = Mix(Mix(h, first.MediaType), first.CharSet);
        var parsed = MediaTypeHeaderValue.Parse("text/html; charset=us-ascii");
        h = Mix(Mix(h, parsed.MediaType), parsed.CharSet);
        var content = new ContentDispositionHeaderValue("attachment");
        content.Name = "image";
        content.FileName = x < 0 ? "a.bin" : "b.dat";
        content.FileNameStar = "abc.txt";
        h = Mix(Mix(Mix(h, content.Name), content.FileName), content.FileNameStar);
        var other = ContentDispositionHeaderValue.Parse("inline; filename=\"read me.txt\"");
        return Mix(Mix(h, other.DispositionType), other.FileName);
    }

    public static int TypedHeaders(int x)
    {
        var req = new HttpRequestMessage();
        var res = new HttpResponseMessage();
        req.Headers.Authorization = new AuthenticationHeaderValue("Example", "local");
        req.Headers.ProxyAuthorization = new AuthenticationHeaderValue("Other");
        req.Headers.Referrer = new Uri("https://sample.invalid/entry");
        req.Headers.CacheControl = new CacheControlHeaderValue();
        req.Headers.CacheControl.NoCache = x < 0;
        res.Headers.CacheControl = req.Headers.CacheControl;
        res.Headers.Location = req.Headers.Referrer;
        res.Headers.ETag = new EntityTagHeaderValue("\"sample\"");
        int h = Mix(Mix(x, req.Headers.Authorization.Parameter), req.Headers.ProxyAuthorization.Scheme);
        h = Mix(Mix(h, res.Headers.Location.AbsolutePath), res.Headers.ETag.Tag);
        h += res.Headers.CacheControl.NoCache ? 41 : 43;
        h += req.Headers.Contains("Authorization") ? 47 : 53;
        req.Headers.Clear();
        return h + (req.Headers.Authorization == null ? 59 : 61);
    }

    public static int ContentRanges(int x)
    {
        var a = new ContentRangeHeaderValue(10L);
        var b = new ContentRangeHeaderValue(2L, 4L);
        var c = new ContentRangeHeaderValue(1L, 3L, 10L);
        c.Unit = "records";
        var d = ContentRangeHeaderValue.Parse(x == 0 ? "bytes */10" : "bytes 1-2/*");
        int h = (a.HasLength ? 3 : 5) + (b.HasRange ? 7 : 11) + (b.HasLength ? 13 : 17);
        h += (d.HasRange ? 19 : 23) + (d.HasLength ? 29 : 31);
        return Mix(Mix(h + x, a.Unit), c.Unit);
    }

    public static int InvalidHeaders(int x)
    {
        int h = x;
        try { h = Mix(h, ProductHeaderValue.Parse("bad value").Name); }
        catch (FormatException) { h ^= 71; }
        try { h = Mix(h, new ViaHeaderValue("1", "a b").ProtocolVersion); }
        catch (FormatException) { h ^= 73; }
        try { h = Mix(h, new WarningHeaderValue(1000, "x", "\"msg\"").Text); }
        catch (ArgumentOutOfRangeException) { h ^= 79; }
        try { h = Mix(h, new ContentRangeHeaderValue(2, 1).Unit); }
        catch (ArgumentOutOfRangeException) { h ^= 83; }
        return h;
    }
}
