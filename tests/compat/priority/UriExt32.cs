using System;
using System.Net.Http.Headers;
using System.Net.WebSockets;

public static class UriExt32Cases
{
    public static int Quoted(int x)
    {
        var first = NameValueHeaderValue.Parse("Key=\"A\"");
        var other = NameValueHeaderValue.Parse("key=\"a\"");
        if (first.Equals(other)) return 1;
        other.Value = x > 0 ? "\"A\"" : "A";
        return first.Equals(other) && first.GetHashCode() == other.GetHashCode() ? 2 : 3;
    }

    public static int HeaderKind(int x)
    {
        var first = MediaTypeHeaderValue.Parse("text/plain");
        var second = MediaTypeWithQualityHeaderValue.Parse("text/plain");
        int result = first.Equals(second) && second.Equals(first) ? 1 : 0;
        second.CharSet = x < 0 ? "utf-8" : null;
        if (second.Equals(first)) result += 2;
        if (second.Equals(ProductHeaderValue.Parse("text/plain"))) result += 4;
        return result;
    }

    public static int Channels(int x)
    {
        var options = new WebSocketCreationOptions();
        var result = (int)(options.KeepAliveInterval.Ticks + options.KeepAliveTimeout.Ticks);
        options.KeepAliveInterval = TimeSpan.FromTicks(x < 0 ? 0 : 17);
        options.KeepAliveTimeout = TimeSpan.FromTicks(50);
        return result + (int)(options.KeepAliveInterval.Ticks + options.KeepAliveTimeout.Ticks);
    }

    public static int ChannelLimits(int x)
    {
        var options = new WebSocketCreationOptions();
        try
        {
            if (x < 0) options.KeepAliveInterval = TimeSpan.FromTicks(-10001);
            else options.KeepAliveTimeout = TimeSpan.FromTicks(-10001);
            return 0;
        }
        catch (ArgumentOutOfRangeException e) { return e.ParamName.Length; }
    }

    public static int ChannelBounds(int x)
    {
        var options = new WebSocketCreationOptions();
        var value = TimeSpan.FromTicks(x == 0 ? -10000 : x < 0 ? -1 : 0);
        int result = (int)options.KeepAliveInterval.Ticks;
        try
        {
            options.KeepAliveInterval = value;
            options.KeepAliveTimeout = value;
            return result + (int)options.KeepAliveTimeout.Ticks;
        }
        catch (ArgumentOutOfRangeException e) { return result + e.ParamName.Length; }
    }

    public static int Deflate(int x)
    {
        var options = new WebSocketCreationOptions();
        int result = options.DangerousDeflateOptions == null ? 1 : 0;
        var compression = new WebSocketDeflateOptions();
        options.DangerousDeflateOptions = compression;
        compression.ClientMaxWindowBits = x > 0 ? 12 : 14;
        result += options.DangerousDeflateOptions.ClientMaxWindowBits;
        options.DangerousDeflateOptions = null;
        return result + (options.DangerousDeflateOptions == null ? 20 : 30);
    }

    public static int Receive(int x)
    {
        try
        {
            var result = new WebSocketReceiveResult(x, x == 0 ? WebSocketMessageType.Text : WebSocketMessageType.Binary, x > 0);
            return result.Count + (int)result.MessageType * 31 + (result.EndOfMessage ? 5 : 8) +
                (result.CloseStatusDescription == null ? 19 : 17);
        }
        catch (ArgumentOutOfRangeException e) { return e.ParamName.Length; }
    }

    public static int Authentication(int x)
    {
        var left = AuthenticationHeaderValue.Parse("Scheme Param");
        var right = AuthenticationHeaderValue.Parse(x < 0 ? "Scheme param" : "scheme Param");
        bool same = left.Equals(right);
        int result = (same ? 1 : 0) + (right.Equals(left) ? 2 : 0);
        if (same && left.GetHashCode() != right.GetHashCode()) result += 4;
        if (!left.Equals(left) || right.Equals(null)) result += 8;
        return result;
    }

    public static int CacheControl(int x)
    {
        var left = CacheControlHeaderValue.Parse("public, max-age=42");
        var right = CacheControlHeaderValue.Parse(x < 0 ? "max-age=12, public" : "max-age=42, public");
        bool same = left.Equals(right);
        int result = (same ? 1 : 0) + (right.Equals(left) ? 2 : 0);
        if (same && left.GetHashCode() != right.GetHashCode()) result += 4;
        if (!left.Equals(left) || right.Equals(null)) result += 8;
        return result;
    }

    public static int ContentDisposition(int x)
    {
        var left = ContentDispositionHeaderValue.Parse("attachment; name=Data; filename=sample");
        var right = ContentDispositionHeaderValue.Parse(x < 0 ? "attachment; name=Data; filename=other" : "Attachment; filename=Sample; NAME=data");
        bool same = left.Equals(right);
        int result = (same ? 1 : 0) + (right.Equals(left) ? 2 : 0);
        if (same && left.GetHashCode() != right.GetHashCode()) result += 4;
        if (!left.Equals(left) || right.Equals(null)) result += 8;
        return result;
    }

    public static int ContentRange(int x)
    {
        var left = ContentRangeHeaderValue.Parse("bytes 4-8/12");
        var right = ContentRangeHeaderValue.Parse(x < 0 ? "bytes 4-8/14" : "BYTES 4-8/12");
        bool same = left.Equals(right);
        int result = (same ? 1 : 0) + (right.Equals(left) ? 2 : 0);
        if (same && left.GetHashCode() != right.GetHashCode()) result += 4;
        if (!left.Equals(left) || right.Equals(null)) result += 8;
        return result;
    }

    public static int EntityTag(int x)
    {
        var left = EntityTagHeaderValue.Parse("W/\"Rev\"");
        var right = EntityTagHeaderValue.Parse(x < 0 ? "W/\"rev\"" : "W/\"Rev\"");
        bool same = left.Equals(right);
        int result = (same ? 1 : 0) + (right.Equals(left) ? 2 : 0);
        if (same && left.GetHashCode() != right.GetHashCode()) result += 4;
        if (!left.Equals(left) || right.Equals(null)) result += 8;
        return result;
    }

    public static int MediaType(int x)
    {
        var left = MediaTypeHeaderValue.Parse("text/plain; charset=UTF-8; a=b");
        var right = MediaTypeHeaderValue.Parse(x < 0 ? "text/plain; charset=UTF-8; a=c" : "TEXT/plain; a=B; CHARSET=utf-8");
        bool same = left.Equals(right);
        int result = (same ? 1 : 0) + (right.Equals(left) ? 2 : 0);
        if (same && left.GetHashCode() != right.GetHashCode()) result += 4;
        if (!left.Equals(left) || right.Equals(null)) result += 8;
        return result;
    }

    public static int MediaTypeWithQuality(int x)
    {
        var left = MediaTypeWithQualityHeaderValue.Parse("image/png; q=0.8");
        var right = MediaTypeWithQualityHeaderValue.Parse(x < 0 ? "image/png; q=0.4" : "IMAGE/PNG; Q=0.8");
        bool same = left.Equals(right);
        int result = (same ? 1 : 0) + (right.Equals(left) ? 2 : 0);
        if (same && left.GetHashCode() != right.GetHashCode()) result += 4;
        if (!left.Equals(left) || right.Equals(null)) result += 8;
        return result;
    }

    public static int NameValue(int x)
    {
        var left = NameValueHeaderValue.Parse("mode=One");
        var right = NameValueHeaderValue.Parse(x < 0 ? "mode=other" : "MODE=one");
        bool same = left.Equals(right);
        int result = (same ? 1 : 0) + (right.Equals(left) ? 2 : 0);
        if (same && left.GetHashCode() != right.GetHashCode()) result += 4;
        if (!left.Equals(left) || right.Equals(null)) result += 8;
        return result;
    }

    public static int NameValueWithParameters(int x)
    {
        var left = NameValueWithParametersHeaderValue.Parse("mode=One; a=b; p=q");
        var right = NameValueWithParametersHeaderValue.Parse(x < 0 ? "mode=One; a=b; p=u" : "MODE=one; P=q; A=B");
        bool same = left.Equals(right);
        int result = (same ? 1 : 0) + (right.Equals(left) ? 2 : 0);
        if (same && left.GetHashCode() != right.GetHashCode()) result += 4;
        if (!left.Equals(left) || right.Equals(null)) result += 8;
        return result;
    }

    public static int Product(int x)
    {
        var left = ProductHeaderValue.Parse("Client/v1");
        var right = ProductHeaderValue.Parse(x < 0 ? "Client/v2" : "client/V1");
        bool same = left.Equals(right);
        int result = (same ? 1 : 0) + (right.Equals(left) ? 2 : 0);
        if (same && left.GetHashCode() != right.GetHashCode()) result += 4;
        if (!left.Equals(left) || right.Equals(null)) result += 8;
        return result;
    }

    public static int ProductInfo(int x)
    {
        var left = ProductInfoHeaderValue.Parse("Client/v1");
        var right = ProductInfoHeaderValue.Parse(x < 0 ? "Client/v2" : "client/V1");
        bool same = left.Equals(right);
        int result = (same ? 1 : 0) + (right.Equals(left) ? 2 : 0);
        if (same && left.GetHashCode() != right.GetHashCode()) result += 4;
        if (!left.Equals(left) || right.Equals(null)) result += 8;
        return result;
    }

    public static int RangeCondition(int x)
    {
        var left = RangeConditionHeaderValue.Parse("\"Rev\"");
        var right = RangeConditionHeaderValue.Parse(x < 0 ? "\"rev\"" : "\"Rev\"");
        bool same = left.Equals(right);
        int result = (same ? 1 : 0) + (right.Equals(left) ? 2 : 0);
        if (same && left.GetHashCode() != right.GetHashCode()) result += 4;
        if (!left.Equals(left) || right.Equals(null)) result += 8;
        return result;
    }

    public static int Range(int x)
    {
        var left = RangeHeaderValue.Parse("bytes=3-6,10-");
        var right = RangeHeaderValue.Parse(x < 0 ? "bytes=3-7,10-" : "BYTES=3-6, 10-");
        bool same = left.Equals(right);
        int result = (same ? 1 : 0) + (right.Equals(left) ? 2 : 0);
        if (same && left.GetHashCode() != right.GetHashCode()) result += 4;
        if (!left.Equals(left) || right.Equals(null)) result += 8;
        return result;
    }

    public static int RetryCondition(int x)
    {
        var left = RetryConditionHeaderValue.Parse("0042");
        var right = RetryConditionHeaderValue.Parse(x < 0 ? "44" : "42");
        bool same = left.Equals(right);
        int result = (same ? 1 : 0) + (right.Equals(left) ? 2 : 0);
        if (same && left.GetHashCode() != right.GetHashCode()) result += 4;
        if (!left.Equals(left) || right.Equals(null)) result += 8;
        return result;
    }

    public static int StringWithQuality(int x)
    {
        var left = StringWithQualityHeaderValue.Parse("gzip; q=0.8");
        var right = StringWithQualityHeaderValue.Parse(x < 0 ? "gzip; q=0.5" : "GZIP; Q=0.800");
        bool same = left.Equals(right);
        int result = (same ? 1 : 0) + (right.Equals(left) ? 2 : 0);
        if (same && left.GetHashCode() != right.GetHashCode()) result += 4;
        if (!left.Equals(left) || right.Equals(null)) result += 8;
        return result;
    }

    public static int TransferCoding(int x)
    {
        var left = TransferCodingHeaderValue.Parse("custom; a=b; p=q");
        var right = TransferCodingHeaderValue.Parse(x < 0 ? "custom; a=b; p=x" : "Custom; P=q; A=B");
        bool same = left.Equals(right);
        int result = (same ? 1 : 0) + (right.Equals(left) ? 2 : 0);
        if (same && left.GetHashCode() != right.GetHashCode()) result += 4;
        if (!left.Equals(left) || right.Equals(null)) result += 8;
        return result;
    }

    public static int TransferCodingWithQuality(int x)
    {
        var left = TransferCodingWithQualityHeaderValue.Parse("gzip; q=0.8");
        var right = TransferCodingWithQualityHeaderValue.Parse(x < 0 ? "gzip; q=0.9" : "GZIP; Q=0.8");
        bool same = left.Equals(right);
        int result = (same ? 1 : 0) + (right.Equals(left) ? 2 : 0);
        if (same && left.GetHashCode() != right.GetHashCode()) result += 4;
        if (!left.Equals(left) || right.Equals(null)) result += 8;
        return result;
    }

    public static int Via(int x)
    {
        var left = ViaHeaderValue.Parse("HTTP/1.1 proxy (a)");
        var right = ViaHeaderValue.Parse(x < 0 ? "HTTP/1.1 proxy (b)" : "http/1.1 PROXY (a)");
        bool same = left.Equals(right);
        int result = (same ? 1 : 0) + (right.Equals(left) ? 2 : 0);
        if (same && left.GetHashCode() != right.GetHashCode()) result += 4;
        if (!left.Equals(left) || right.Equals(null)) result += 8;
        return result;
    }

    public static int Warning(int x)
    {
        var left = WarningHeaderValue.Parse("110 host \"Notice\"");
        var right = WarningHeaderValue.Parse(x < 0 ? "110 host \"notice\"" : "110 HOST \"Notice\"");
        bool same = left.Equals(right);
        int result = (same ? 1 : 0) + (right.Equals(left) ? 2 : 0);
        if (same && left.GetHashCode() != right.GetHashCode()) result += 4;
        if (!left.Equals(left) || right.Equals(null)) result += 8;
        return result;
    }

    public static int Builder(int x)
    {
        var a = new UriBuilder("https://example.invalid:443/a");
        var b = new UriBuilder(x < 0 ? "https://example.invalid/b" : "https://EXAMPLE.invalid/a");
        return (a.Equals(b) ? 10 : 0) + (a.GetHashCode() == b.GetHashCode() ? 1 : 0) + a.ToString().Length;
    }

    public static int Address(int x)
    {
        var a = new Uri("https://example.invalid:443/a");
        var b = new Uri(x < 0 ? "https://example.invalid/b" : "https://EXAMPLE.invalid/a");
        return (a.Equals((object)b) ? 10 : 0) + (a.GetHashCode() == b.GetHashCode() ? 1 : 0) + a.ToString().Length;
    }
}
