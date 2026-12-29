using System;
using System.Net;
using System.Net.Http;
using System.Net.Http.Headers;

public static class Cookies32Cases
{
    static int Mix(int x, string s)
    {
        if (s == null) return x ^ 175;
        for (int i = 0; i < s.Length; i++) x = x * 31 + s[i];
        return x * 17 + s.Length;
    }

    static Uri Target() => new Uri("https://node.example.test/docs/api/page");

    public static int AddOne(int x)
    {
        var c = new Cookie("flavor", x == 0 ? "apple" : "pear");
        var jar = new CookieContainer();
        jar.Add(Target(), c);
        c.Value = "lemon";
        var v = jar.GetCookies(Target())["FLAVOR"];
        return Mix(Mix(Mix(Mix(x + jar.Count, v.Value), v.Domain), v.Path), c.Domain);
    }

    public static int AddList(int x)
    {
        var list = new CookieCollection();
        list.Add(new Cookie("fruit", "fig"));
        if (x != 0) list.Add(new Cookie("color", "blue", "/docs"));
        var jar = new CookieContainer();
        jar.Add(Target(), list);
        list.Clear();
        return Mix(jar.Count, jar.GetCookieHeader(Target()));
    }

    public static int Direct(int x)
    {
        var jar = new CookieContainer();
        var a = new Cookie("A", "1", "/", "example.test");
        jar.Add(a);
        var items = new CookieCollection();
        items.Add(new Cookie("B", "2", "/", "example.test"));
        if (x >= 0) items.Add(new Cookie("a", "3", "/", "EXAMPLE.TEST"));
        jar.Add(items);
        return Mix(x ^ jar.Count, jar.GetCookieHeader(Target()));
    }

    public static int Domain(int x)
    {
        var jar = new CookieContainer();
        jar.Add(Target(), new Cookie("host", "yes", "/"));
        jar.Add(Target(), new Cookie("all", "yes", "/", ".example.test"));
        var s = x == 0 ? "https://example.test/" : x < 0 ? "https://next.node.example.test/" : "https://other.test/";
        return Mix(jar.Count, jar.GetCookieHeader(new Uri(s)));
    }

    public static int Paths(int x)
    {
        var jar = new CookieContainer();
        jar.Add(Target(), new Cookie("a", "1", "/docs"));
        jar.Add(Target(), new Cookie("a", "2", "/docs/api"));
        jar.Add(Target(), new Cookie("z", "3", "/"));
        return Mix(x, jar.GetCookieHeader(new Uri(x == 0 ? "https://node.example.test/docs" :
            x > 0 ? "https://node.example.test/docs/api/other" : "https://node.example.test/docs-old")));
    }

    public static int Flags(int x)
    {
        var jar = new CookieContainer();
        jar.SetCookies(Target(), "color=red; Secure; HttpOnly; Domain=.example.test; Path=/docs");
        var c = jar.GetAllCookies()[0];
        var uri = x == 0 ? Target() : new Uri("http://example.test/docs");
        return Mix(Mix(Mix((c.HttpOnly ? 19 : 2) + (c.Secure ? 6 : 9), c.Domain), c.Path), jar.GetCookieHeader(uri));
    }

    public static int Mutable(int x)
    {
        var jar = new CookieContainer();
        jar.SetCookies(Target(), "mode=slow, theme=green");
        var c = jar.GetCookies(Target());
        c["Mode"].Value = x < 0 ? "off" : "fast";
        c.Clear();
        return Mix(jar.Count, jar.GetCookieHeader(Target()));
    }

    public static int Parse(int x)
    {
        var jar = new CookieContainer();
        jar.SetCookies(Target(), x < 0 ? "one=1; other=2" : x == 0 ? "test" : "x=4; Path=/else");
        return Mix(Mix(jar.Count, jar.GetAllCookies()[0].Value), jar.GetCookieHeader(Target()));
    }

    public static int Replace(int x)
    {
        var jar = new CookieContainer();
        jar.SetCookies(Target(), "a=0,b=1");
        jar.SetCookies(Target(), x < 0 ? "A=2; Max-Age=0" : x == 0 ? "" : "a=3");
        return Mix(jar.Count, jar.GetCookieHeader(Target()));
    }

    public static int Port(int x)
    {
        var jar = new CookieContainer();
        jar.SetCookies(Target(), "mode=fast; Port=\"443,8443\"");
        var target = x < 0 ? "https://node.example.test:8443/docs/api/" : x == 0 ?
            "http://node.example.test/docs/api/" : "https://node.example.test/docs/api/";
        return Mix(jar.GetAllCookies()[0].Version, jar.GetCookieHeader(new Uri(target)));
    }

    public static int PathDefault(int x)
    {
        var uri = new Uri(x == 0 ? "https://example.test/" : x > 0 ?
            "https://example.test/root/sub/" : "https://example.test/head");
        var jar = new CookieContainer();
        jar.Add(uri, new Cookie("fruit", "lime"));
        return Mix(jar.GetCookies(uri).Count, jar.GetAllCookies()[0].Path);
    }

    public static int Expiration(int x)
    {
        var c = new Cookie("city", "Oslo");
        int k = c.Expired ? 8 : c.Expires.Year;
        c.Expires = new DateTime(x < 0 ? 2001 : 2085, 5, 3);
        c.Expired = false;
        k = k * 7 + c.Expires.Year + (c.Expired ? 22 : 6);
        c.Expired = true;
        return k + (c.Expired ? 93 : 11) + (int)c.Expires.Kind;
    }

    public static int ExpireInJar(int x)
    {
        var jar = new CookieContainer();
        jar.SetCookies(Target(), "city=Rome");
        jar.GetAllCookies()[0].Expired = x != 0;
        int old = jar.Count * 10 + jar.GetAllCookies().Count;
        return old * 100 + jar.GetCookies(Target()).Count * 10 + jar.Count;
    }

    public static int Stamp(int x)
    {
        var c = x == 0 ? new Cookie() : new Cookie("number", "four");
        var time = c.TimeStamp;
        return (int)time.Kind + (time.Year > 2000 ? 2 : 1) + (time == c.TimeStamp ? 8 : 16);
    }

    public static int Limit(int x)
    {
        var jar = new CookieContainer(2, 2, 20);
        jar.SetCookies(Target(), "a=1,b=2");
        if (x != 0) jar.Add(Target(), new Cookie("c", "3"));
        return Mix(jar.Count, jar.GetCookieHeader(Target()));
    }

    public static int NoUri(int x)
    {
        var jar = new CookieContainer();
        try
        {
            if (x == 0) jar.SetCookies(null, "x=2");
            if (x < 0) jar.GetCookies(null);
            if (x > 0) jar.GetCookieHeader(null);
            return 0;
        }
        catch (ArgumentNullException e) { return Mix(x, e.ParamName); }
    }

    public static int NoInput(int x)
    {
        var jar = new CookieContainer();
        try
        {
            if (x == 0) jar.SetCookies(Target(), null);
            if (x < 0) jar.Add(Target(), (Cookie)null);
            if (x > 0) jar.Add((CookieCollection)null);
            return 0;
        }
        catch (ArgumentNullException e) { return Mix(x, e.ParamName); }
    }

    public static int Reject(int x)
    {
        var jar = new CookieContainer(10, 10, 4);
        try
        {
            if (x == 0) jar.Add(new Cookie("x", "bad"));
            else if (x > 0) jar.Add(Target(), new Cookie("x", "large"));
            else jar.Add(Target(), new Cookie("x", "v", "/", "other.test"));
            return 0;
        }
        catch (CookieException) { return 7 + jar.Count; }
        catch (ArgumentException e) { return Mix(x, e.ParamName); }
    }

    public static int Handler(int x)
    {
        var h = new HttpClientHandler();
        var jar = h.CookieContainer;
        jar.Add(Target(), new Cookie("x", "one"));
        if (x != 0) h.CookieContainer = new CookieContainer(15);
        return h.CookieContainer.Capacity * 10 + h.CookieContainer.Count;
    }

    public static int SocketHandler(int x)
    {
        var h = new SocketsHttpHandler();
        var jar = new CookieContainer(6, 2, 20);
        h.CookieContainer = jar;
        if (x < 0) h.CookieContainer = null;
        jar.Add(Target(), new Cookie("c", "demo"));
        return h.CookieContainer.Count + h.CookieContainer.Capacity * 2;
    }

    public static int HandlerReject(int x)
    {
        var h = new HttpClientHandler();
        try { h.CookieContainer = null; return 1; }
        catch (ArgumentNullException e) { return Mix(x, e.ParamName); }
    }

    public static int Dates(int x)
    {
        var jar = new CookieContainer();
        if (x < 0) jar.SetCookies(Target(), "x=one; Expires=Wed, 21 Oct 2015 07:28:00 GMT, y=two");
        else jar.SetCookies(Target(), "x=one; Expires=Fri, 01 Jan 2100 12:34:56 GMT");
        return Mix(jar.Count, jar.GetCookieHeader(Target()));
    }

    public static int Trim(int x)
    {
        var jar = new CookieContainer(6, 4, 50);
        jar.SetCookies(Target(), "red=1,green=2,blue=3");
        jar.PerDomainCapacity = x > 0 ? 2 : 1;
        return Mix(jar.Count, jar.GetCookieHeader(Target()));
    }

    public static int Quoted(int x)
    {
        var jar = new CookieContainer();
        jar.SetCookies(Target(), x < 0 ? "sample=\"a,b\"; Comment=Demo" : "sample=\"a;b\"; HttpOnly");
        var cookie = jar.GetCookies(Target())[0];
        return Mix(Mix(cookie.HttpOnly ? 30 : 9, cookie.Comment), cookie.Value);
    }

    public static int InvalidHeader(int x)
    {
        var jar = new CookieContainer();
        try
        {
            jar.SetCookies(Target(), x < 0 ? "x=4; Domain=.test" : x == 0 ? "=oops" : "mode=one; Version=bad");
            return -1;
        }
        catch (CookieException) { return jar.Count; }
    }

    public static int AliasDate(int x)
    {
        var jar = new CookieContainer();
        var cookie = new Cookie("brand", "plain");
        jar.Add(Target(), cookie);
        var view = jar.GetAllCookies()[0];
        return Mix(x + (cookie.TimeStamp == view.TimeStamp ? 9 : 1), view.ToString());
    }

    public static int Product(int x)
    {
        bool ok = ProductHeaderValue.TryParse(x < 0 ? "unit/" : x == 0 ? "sample" : "sample/7.1", out var p);
        if (!ok) return p == null ? 71 : 72;
        return Mix(Mix(x, p.Name), p.Version);
    }

    public static int ProductInfo(int x)
    {
        var initial = new ProductInfoHeaderValue("(initial)");
        bool ok = ProductInfoHeaderValue.TryParse(x < 0 ? "(invalid" : x == 0 ? "unit/6" : "(demo)", out initial);
        if (!ok) return initial == null ? 1 : 2;
        return initial.Product != null ? Mix(x, initial.Product.Version) : Mix(x, initial.Comment);
    }

    public static int Scheme(int x)
    {
        var input = x < 0 ? "@" : x == 0 ? "Example" : "Example sample";
        if (!AuthenticationHeaderValue.TryParse(input, out var s)) return s == null ? 33 : 37;
        return Mix(Mix(1, s.Scheme), s.Parameter);
    }

    public static int Pair(int x)
    {
        bool ok = NameValueHeaderValue.TryParse(x == 0 ? null : x > 0 ? "key=\"a b\"" : "a=", out var v);
        return ok ? Mix(Mix(0, v.Name), v.Value) : v == null ? 90 : 80;
    }

    public static int Via(int x)
    {
        var input = x == 0 ? "HTTP/1.1 proxy (note)" : x < 0 ? "test/" : "2 edge";
        if (!ViaHeaderValue.TryParse(input, out var v)) return v == null ? 7 : 8;
        return Mix(Mix(Mix(Mix(x, v.ReceivedBy), v.ProtocolVersion), v.Comment), v.ProtocolName);
    }

    public static int Warning(int x)
    {
        var s = x == 0 ? "112 node \"example\"" : x < 0 ? "1000 hop \"out\"" : "bad";
        if (!WarningHeaderValue.TryParse(s, out var w)) return w == null ? 3 : 2;
        return Mix(Mix(w.Code, w.Text), w.Agent);
    }

    public static int Tag(int x)
    {
        var s = x == 0 ? "*" : x < 0 ? "W/\"sample\"" : "untagged";
        if (!EntityTagHeaderValue.TryParse(s, out var v)) return v == null ? 8 : 9;
        return Mix(v.IsWeak ? 61 : 9, v.Tag);
    }

    public static int Media(int x)
    {
        var s = x == 0 ? "text/plain; charset=utf-8" : x > 0 ? "sample" : "application/octet-stream";
        if (!MediaTypeHeaderValue.TryParse(s, out var m)) return m == null ? 2 : 1;
        return Mix(Mix(x, m.MediaType), m.CharSet);
    }

    public static int Coding(int x)
    {
        var s = x == 0 ? "gzip" : x < 0 ? "bad coding" : "chunked";
        if (!TransferCodingHeaderValue.TryParse(s, out var m)) return m == null ? 3 : 4;
        return Mix(x, m.Value);
    }

    public static int Disposition(int x)
    {
        var s = x == 0 ? "attachment; filename=demo.txt" : x < 0 ? "" : "inline; name=x";
        if (!ContentDispositionHeaderValue.TryParse(s, out var v)) return v == null ? 31 : 21;
        return Mix(Mix(Mix(x, v.DispositionType), v.Name), v.FileName);
    }

    public static int ContentRange(int x)
    {
        var s = x == 0 ? "bytes 3-4/9" : x < 0 ? "bytes */10" : "bytes 4-3/*";
        if (!ContentRangeHeaderValue.TryParse(s, out var v)) return v == null ? 2 : 3;
        return Mix((v.HasLength ? 41 : 11) + (v.HasRange ? 2 : 3), v.Unit);
    }

    public static int Render(int x)
    {
        var c = new Cookie("sample", "fruit", "/docs", "example.test");
        c.Version = x < 0 ? 1 : x == 0 ? 2 : 0;
        if (x == -1) c.Port = "\"443\"";
        return Mix(x, c.ToString());
    }

    public static int Equal(int x)
    {
        var a = new Cookie("x", "V", "/p", "example.test");
        var b = new Cookie("X", x < 0 ? "v" : "V", "/p", "EXAMPLE.TEST");
        b.Secure = true;
        if (x == 0) b.Version = 1;
        return a.Equals(b) ? a.GetHashCode() == b.GetHashCode() ? 3 : 5 : 7;
    }

    public static int RangeText(int x)
    {
        var r = new RangeHeaderValue();
        r.Unit = x == 0 ? "items" : "bytes";
        var parsed = RangeHeaderValue.Parse(x < 0 ? "bytes= 4 - 8 , -7" : "items=01-");
        int n = Mix(x, r.ToString());
        return Mix(Mix(n, parsed.Unit), parsed.ToString());
    }

    public static int RangeTry(int x)
    {
        var input = x < 0 ? "bytes=4-3" : x == 0 ? "text=0-0,9-" : "bytes=-";
        if (!RangeHeaderValue.TryParse(input, out var value)) return value == null ? 7 : 3;
        value.Unit = "cells";
        return Mix(x, value.ToString());
    }

    public static int Retry(int x)
    {
        var v = new RetryConditionHeaderValue(TimeSpan.FromMilliseconds(x == 0 ? 1000 : x < 0 ? -2000 : 2999));
        var t = RetryConditionHeaderValue.Parse(x == 0 ? "240" : "Wed, 21 Oct 2015 07:28:00 GMT");
        return Mix(Mix(x, v.ToString()), t.ToString());
    }

    public static int RetryTry(int x)
    {
        var input = x < 0 ? "-1" : x == 0 ? "2147483648" : "2147483647";
        if (!RetryConditionHeaderValue.TryParse(input, out var result)) return result == null ? 4 : 1;
        return Mix(x, result.ToString());
    }

    public static int RetryInvalid(int x)
    {
        try
        {
            return new RetryConditionHeaderValue(TimeSpan.FromDays(30000)).ToString().Length;
        }
        catch (ArgumentOutOfRangeException e) { return Mix(x, e.ParamName); }
    }

    public static int Conditional(int x)
    {
        var tag = new EntityTagHeaderValue("\"first\"", x < 0);
        var a = new RangeConditionHeaderValue(tag);
        var b = new RangeConditionHeaderValue("\"second\"");
        return Mix(Mix(Mix(x, a.EntityTag.Tag), a.ToString()), b.ToString());
    }

    public static int ConditionalTry(int x)
    {
        var input = x == 0 ? "\"abc\"" : x < 0 ? "W/\"weak\"" : "*";
        if (!RangeConditionHeaderValue.TryParse(input, out var result)) return result == null ? 17 : 22;
        return Mix(result.EntityTag.IsWeak ? 3 : 5, result.ToString());
    }

    public static int ConditionalDate(int x)
    {
        var parsed = RangeConditionHeaderValue.Parse("Wed, 21 Oct 2015 07:28:00 GMT");
        var value = new DateTimeOffset(2020, 4, 9, 8, 40, 0, TimeSpan.Zero);
        var condition = new RangeConditionHeaderValue(value);
        var retry = new RetryConditionHeaderValue(value);
        return Mix(Mix(Mix(x + (parsed.EntityTag == null ? 1 : 4), parsed.ToString()),
            condition.ToString()), retry.ToString());
    }

    public static int ConditionalError(int x)
    {
        try
        {
            if (x == 0) return new RangeConditionHeaderValue((EntityTagHeaderValue)null).ToString().Length;
            return new RangeConditionHeaderValue(x < 0 ? (string)null : "W/\"weak\"").ToString().Length;
        }
        catch (ArgumentNullException e) { return Mix(x, e.ParamName); }
        catch (FormatException) { return x + 30; }
    }

    public static int ParameterPair(int x)
    {
        var p = new NameValueWithParametersHeaderValue("demo");
        p.Value = "first";
        var q = new NameValueWithParametersHeaderValue("key", x < 0 ? "a" : "b");
        var r = NameValueWithParametersHeaderValue.Parse("one = 1; two=2; flag");
        return Mix(Mix(Mix(Mix(Mix(x, p.Value), q.Name), q.ToString()), r.Name), r.ToString());
    }

    public static int ParameterTry(int x)
    {
        var input = x < 0 ? "a=" : x == 0 ? "a; b; c=2" : "k=\"v\"; arg=\"one; two\"";
        if (!NameValueWithParametersHeaderValue.TryParse(input, out var pair)) return pair == null ? 6 : 0;
        return Mix(Mix(x, pair.ToString()), pair.Value);
    }

    public static int QualityMedia(int x)
    {
        var plain = new MediaTypeWithQualityHeaderValue("text/plain");
        var weighted = new MediaTypeWithQualityHeaderValue("text/xml", x == 0 ? 1.0 : 0.25);
        weighted.CharSet = "utf-8";
        return Mix(Mix(Mix(x, plain.MediaType), weighted.CharSet), weighted.ToString());
    }

    public static int MediaTry(int x)
    {
        var parsed = MediaTypeWithQualityHeaderValue.Parse("text/xml; q=0.5; charset=utf-8");
        int h = Mix(x, parsed.CharSet);
        parsed.CharSet = x < 0 ? "ascii" : null;
        var input = x == 0 ? "image/png" : x < 0 ? "no" : "text/html;q=0.7";
        if (!MediaTypeWithQualityHeaderValue.TryParse(input, out var v)) return v == null ? h : 0;
        return Mix(Mix(h, parsed.ToString()), v.ToString());
    }

    public static int QualityCoding(int x)
    {
        var a = new TransferCodingWithQualityHeaderValue("gzip");
        var b = new TransferCodingWithQualityHeaderValue("custom", x < 0 ? 0 : 0.875);
        var c = TransferCodingWithQualityHeaderValue.Parse("chunked; q=0.4");
        return Mix(Mix(Mix(x, a.Value), b.ToString()), c.ToString());
    }

    public static int CodingTry(int x)
    {
        var raw = x < 0 ? "bad name" : x == 0 ? "gzip;q=0.9" : "deflate; key=1";
        if (!TransferCodingWithQualityHeaderValue.TryParse(raw, out var v)) return v == null ? 0 : 1;
        return Mix(Mix(x, v.Value), v.ToString());
    }

    public static int Accept(int x)
    {
        var message = new HttpRequestMessage();
        var values = message.Headers.Accept;
        values.ParseAdd("text/plain; q=0.6, image/png");
        var item = new MediaTypeWithQualityHeaderValue("text/plain", 0.6);
        int n = values.Contains(item) ? 9 : 3;
        if (x > 0) values.Remove(item);
        if (x < 0) message.Headers.Remove("Accept");
        return n + 100 * values.Count + (message.Headers.Contains("accept") ? 12 : 71);
    }

    public static int Charsets(int x)
    {
        var headers = new HttpRequestMessage().Headers;
        headers.AcceptCharset.ParseAdd("utf-8, ascii;q=0.3");
        headers.AcceptEncoding.Add(new StringWithQualityHeaderValue("gzip", 0.5));
        bool ok = headers.AcceptLanguage.TryParseAdd(x == 0 ? "en, fr;q=0.8" : "it, es;q=2");
        int n = headers.AcceptCharset.Contains(new StringWithQualityHeaderValue("ASCII", 0.3)) ? 3 : 6;
        if (x < 0) headers.AcceptEncoding.Clear();
        return n + (ok ? 20 : 10) + headers.AcceptEncoding.Count * 100 + headers.AcceptLanguage.Count * 1000;
    }

    public static int Transfer(int x)
    {
        var headers = new HttpRequestMessage().Headers;
        headers.TE.ParseAdd("gzip; q=0.3, deflate");
        if (x != 0) headers.TE.Add(new TransferCodingWithQualityHeaderValue("extra", 0.1));
        return (headers.TE.Remove(new TransferCodingWithQualityHeaderValue("gzip", 0.3)) ? 22 : 19) +
            headers.TE.Count;
    }

    public static int Expectation(int x)
    {
        var h = new HttpRequestMessage().Headers;
        var item = NameValueWithParametersHeaderValue.Parse("demo=yes; version=2; flag");
        h.Expect.Add(item);
        bool found = h.Expect.Contains(NameValueWithParametersHeaderValue.Parse("Demo=YES; flag; version=2"));
        if (x < 0) h.Expect.Clear();
        return h.Expect.Count * 7 + (found ? 1 : 0);
    }

    public static int RangeMessage(int x)
    {
        var h = new HttpRequestMessage().Headers;
        h.Range = RangeHeaderValue.Parse("bytes=5-9");
        h.IfRange = new RangeConditionHeaderValue("\"memo\"");
        int n = Mix(Mix(x, h.Range.Unit), h.IfRange.EntityTag.Tag);
        if (x < 0) h.Range = null;
        if (x > 0) h.Remove("If-Range");
        return n + (h.Contains("Range") ? 2 : 0) + (h.IfRange == null ? 4 : 0);
    }

    public static int RetryMessage(int x)
    {
        var h = new HttpResponseMessage().Headers;
        h.RetryAfter = RetryConditionHeaderValue.Parse("18");
        int n = Mix(x, h.RetryAfter.ToString());
        if (x < 0) h.Clear();
        if (x > 0) h.RetryAfter = null;
        return n + (h.Contains("Retry-After") ? 7 : 10);
    }

public static int Quality(int x)
    {
        var first = new StringWithQualityHeaderValue("blue");
        var second = new StringWithQualityHeaderValue("yellow", x > 0 ? 1.0 : x < 0 ? 0.975 : 0.0);
        return Mix(Mix(Mix(x, first.Value), first.ToString()), second.ToString());
    }

    public static int QualityParse(int x)
    {
        var input = x < 0 ? "ab;q=.4" : x == 0 ? "apple ; Q = 0.3755" : "pear";
        if (!StringWithQualityHeaderValue.TryParse(input, out var item)) return item == null ? 9 : 2;
        var alternative = StringWithQualityHeaderValue.Parse("t;q=0.125");
        return Mix(Mix(Mix(x, item.Value), item.ToString()), alternative.ToString());
    }

    public static int QualityRange(int x)
    {
        try { return new StringWithQualityHeaderValue("a", x == 0 ? double.NaN : x < 0 ? -1 : 1.2).Value.Length; }
        catch (ArgumentOutOfRangeException e) { return Mix(x, e.ParamName); }
    }

    public static int CacheFlags(int x)
    {
        var flags = CacheControlHeaderValue.Parse(x < 0 ? "no-store, no-cache, max-age=30" :
            x == 0 ? "private, max-stale=4, only-if-cached" : "public, immutable, proxy-revalidate");
        flags.NoTransform = true;
        return Mix((flags.NoCache ? 35 : 14) + (flags.Private ? 3 : 0), flags.ToString());
    }

    public static int CacheTry(int x)
    {
        var input = x == 0 ? "max-age=bad" : x < 0 ? "public, no-store" : "max-stale, private";
        if (!CacheControlHeaderValue.TryParse(input, out var value)) return value == null ? 9 : 6;
        return Mix(value.MaxStale ? 30 : 10, value.ToString());
    }

    public static int FormatProduct(int x)
    {
        var value = ProductInfoHeaderValue.Parse(x > 0 ? "kit/3" : "(demo)");
        var name = new NameValueHeaderValue("sample", "note");
        var item = ProductHeaderValue.Parse("kit/7");
        return Mix(Mix(Mix(x, value.ToString()), name.ToString()), item.ToString());
    }

    public static int FormatRange(int x)
    {
        var value = ContentRangeHeaderValue.Parse(x == 0 ? "bytes */12" : x < 0 ?
            "bytes 16-40/*" : "bytes 0-2999999999/3000000000");
        var tag = new EntityTagHeaderValue("\"a\"", x < 0);
        return Mix(Mix(x, value.ToString()), tag.ToString());
    }

    public static int FormatVia(int x)
    {
        var route = ViaHeaderValue.Parse(x == 0 ? "2 edge" : "HTTP/1.1 hop (abc)");
        var warning = new WarningHeaderValue(110, "node", "\"note\"");
        var scheme = new AuthenticationHeaderValue("Sample", x < 0 ? null : "item");
        return Mix(Mix(Mix(x, route.ToString()), warning.ToString()), scheme.ToString());
    }

}
