using System;
using System.Net;
using System.Net.Http;
using System.Net.Security;
using System.Security.Authentication;

public static class Service32Cases
{
    private static int Mix(int h, string text)
    {
        if (text == null) return h ^ 101;
        for (int i = 0; i < text.Length; ++i) h = unchecked(h * 31 + text[i]);
        return h ^ 59;
    }

    public static int ProxyText(int x)
    {
        var p = new WebProxy("test.invalid");
        var second = new WebProxy("test.invalid:83", x < 0);
        int h = Mix(x, p.Address.OriginalString);
        h = Mix(h, second.Address.AbsoluteUri);
        var third = new WebProxy("https://TEST.invalid:40/path", x & 65535);
        h = Mix(h + (second.BypassProxyOnLocal ? 1 : 0), third.Address.OriginalString);
        return Mix(h, third.Address.AbsoluteUri);
    }

    public static int ProxyUri(int x)
    {
        var target = new Uri("http://node.invalid/path");
        var a = new WebProxy();
        var b = new WebProxy(target);
        var c = new WebProxy(target, x < 0);
        int h = a.Address == null && b.Address == target ? 17 : 3;
        a.Address = target;
        b.Address = null;
        a.BypassProxyOnLocal = x >= 0;
        h += a.BypassProxyOnLocal && !c.BypassProxyOnLocal ? 1 : 0;
        return Mix(h + (b.Address == null ? 13 : 1), a.Address.AbsoluteUri);
    }

    public static int ProxyList(int x)
    {
        string[] entries = new string[2];
        entries[0] = "first";
        entries[1] = x < 0 ? "alpha" : "beta";
        var p = new WebProxy("example.invalid", false, entries);
        var other = new WebProxy(new Uri("http://sample.invalid"), true, entries);
        entries[0] = "changed";
        var snapshot = p.BypassList;
        int h = Mix(Mix(x, snapshot[0]), snapshot[1]);
        snapshot[1] = "edited";
        h = Mix(h, p.BypassList[1]);
        p.BypassList = entries;
        entries[0] = "again";
        h = Mix(Mix(h, p.BypassList[0]), other.BypassList[0]);
        p.BypassList = null;
        return h + p.BypassList.Length;
    }

    public static int ProxyLookup(int x)
    {
        var target = new Uri(x < 0 ? "https://site.invalid/a" : "http://localhost/a");
        var p = new WebProxy("cache.invalid:987");
        int h = Mix(x, p.GetProxy(target).AbsoluteUri);
        h += p.IsBypassed(target) ? 37 : 0;
        IWebProxy other = new WebProxy();
        return Mix(h + (other.IsBypassed(target) ? 3 : 1), other.GetProxy(target).OriginalString);
    }

    public static int ProxyBadPort(int x)
    {
        try { return new WebProxy("test.invalid", x < 0 ? -2 : 65536).Address.Port; }
        catch (ArgumentOutOfRangeException ex) { return Mix(x, ex.ParamName); }
    }

    public static int ProxyBadList(int x)
    {
        string[] list = new string[1];
        var p = new WebProxy();
        try
        {
            if (x < 0) return p.GetProxy(null).Port;
            if (x == 0) return p.IsBypassed(null) ? 1 : 0;
            p.BypassList = list;
        }
        catch (ArgumentNullException ex) { return Mix(x, ex.ParamName); }
        return 0;
    }

    public static int Handler(int x)
    {
        var handler = new HttpClientHandler();
        int h = (int)handler.AutomaticDecompression + (int)handler.SslProtocols + (int)handler.ClientCertificateOptions;
        h += (int)handler.MaxRequestContentBufferSize + (handler.CheckCertificateRevocationList ? 1 : 0);
        handler.AutomaticDecompression = x < 0 ? DecompressionMethods.Brotli : DecompressionMethods.GZip;
        handler.SslProtocols = SslProtocols.Tls12 | SslProtocols.Tls13;
        handler.CheckCertificateRevocationList = true;
        handler.ClientCertificateOptions = ClientCertificateOption.Manual;
        handler.MaxRequestContentBufferSize = x & 65535;
        h = h * 31 + (int)handler.SslProtocols + (int)handler.ClientCertificateOptions;
        h = h * 31 + (int)handler.AutomaticDecompression + (handler.CheckCertificateRevocationList ? 17 : 0);
        return h + (int)handler.MaxRequestContentBufferSize;
    }

    public static int HandlerLinks(int x)
    {
        var handler = new HttpClientHandler();
        var other = new SocketsHttpHandler();
        int h = handler.CookieContainer.Capacity + other.CookieContainer.PerDomainCapacity;
        if (handler.Proxy == null && other.Proxy == null) h += 71;
        var jar = new CookieContainer();
        handler.CookieContainer = jar;
        other.CookieContainer = handler.CookieContainer;
        jar.MaxCookieSize = 1024 + (x & 15);
        h = h * 31 + other.CookieContainer.MaxCookieSize;
        var p = new WebProxy("unused.invalid");
        handler.Proxy = p;
        other.Proxy = handler.Proxy;
        h = Mix(h, other.Proxy.GetProxy(new Uri("https://site.invalid")).AbsoluteUri);
        handler.Proxy = null;
        return h + (handler.Proxy == null && other.Proxy != null ? 101 : 0);
    }

    public static int SocketOptions(int x)
    {
        var s = new SocketsHttpHandler();
        int h = (int)s.AutomaticDecompression * 31 + (int)s.KeepAlivePingPolicy;
        s.AutomaticDecompression = DecompressionMethods.Deflate | DecompressionMethods.GZip;
        s.KeepAlivePingPolicy = x < 0 ? HttpKeepAlivePingPolicy.WithActiveRequests : HttpKeepAlivePingPolicy.Always;
        var ssl = new SslClientAuthenticationOptions();
        ssl.TargetHost = x < 0 ? "one.invalid" : "two.invalid";
        s.SslOptions = ssl;
        h = Mix(h, s.SslOptions.TargetHost);
        s.SslOptions = null;
        s.CookieContainer = null;
        if (s.SslOptions != null && s.CookieContainer != null) h ^= 317;
        return h * 31 + (int)s.AutomaticDecompression + (int)s.KeepAlivePingPolicy;
    }

    public static int SocketDefaults(int x)
    {
        var s = new SocketsHttpHandler();
        int h = unchecked(x * 31 + (int)s.ConnectTimeout.Ticks);
        h = unchecked(h * 31 + (int)s.KeepAlivePingTimeout.Ticks);
        h = unchecked(h * 31 + (int)s.KeepAlivePingDelay.Ticks);
        h = unchecked(h * 31 + (int)s.PooledConnectionLifetime.Ticks);
        h = unchecked(h * 31 + (int)s.PooledConnectionIdleTimeout.Ticks);
        h = unchecked(h * 31 + (int)s.ResponseDrainTimeout.Ticks);
        return unchecked(h * 31 + (int)s.Expect100ContinueTimeout.Ticks);
    }

    public static int SocketTimes(int x)
    {
        var s = new SocketsHttpHandler();
        var delay = TimeSpan.FromTicks(10000001L + (x & 1023));
        s.ConnectTimeout = delay;
        s.PooledConnectionLifetime = TimeSpan.FromTicks(1);
        s.PooledConnectionIdleTimeout = TimeSpan.FromTicks(0);
        s.KeepAlivePingTimeout = delay;
        s.KeepAlivePingDelay = TimeSpan.FromTicks(-10000);
        s.ResponseDrainTimeout = delay;
        s.Expect100ContinueTimeout = TimeSpan.FromTicks(0);
        int h = (int)s.ConnectTimeout.Ticks + (int)s.KeepAlivePingTimeout.Ticks;
        h = h * 31 + (int)s.KeepAlivePingDelay.Ticks + (int)s.PooledConnectionLifetime.Ticks;
        return h + (int)s.PooledConnectionIdleTimeout.Ticks + (int)s.ResponseDrainTimeout.Ticks +
            (int)s.Expect100ContinueTimeout.Ticks;
    }

    public static int SocketInvalid(int x)
    {
        var s = new SocketsHttpHandler();
        try
        {
            if (x < 0) s.ConnectTimeout = TimeSpan.FromTicks(0);
            else if (x == 0) s.KeepAlivePingDelay = TimeSpan.FromTicks(9999999);
            else s.ResponseDrainTimeout = TimeSpan.FromTicks(21474836480000L);
        }
        catch (ArgumentOutOfRangeException ex) { return Mix(x, ex.ParamName); }
        return 0;
    }

    public static int ClientDefaults(int x)
    {
        var c = new HttpClient();
        int h = Mix(x, c.BaseAddress == null ? null : c.BaseAddress.AbsoluteUri);
        h = unchecked(h * 31 + (int)c.MaxResponseContentBufferSize);
        return unchecked(h * 31 + (int)c.Timeout.Ticks + (int)c.DefaultVersionPolicy);
    }

    public static int ClientOptions(int x)
    {
        var handler = new SocketsHttpHandler();
        var client = new HttpClient(handler, false);
        client.Timeout = TimeSpan.FromTicks(x < 0 ? -10000L : 50000000L);
        client.MaxResponseContentBufferSize = (x & 1023) + 1;
        client.DefaultVersionPolicy = HttpVersionPolicy.RequestVersionOrHigher;
        client.BaseAddress = new Uri("https://unit.invalid/base/");
        int h = Mix((int)client.Timeout.Ticks, client.BaseAddress.AbsoluteUri);
        client.BaseAddress = null;
        client.Dispose();
        handler.MaxConnectionsPerServer = (x & 15) + 1;
        return h + (int)client.MaxResponseContentBufferSize + (int)client.DefaultVersionPolicy +
            handler.MaxConnectionsPerServer;
    }

    public static int ClientInvalid(int x)
    {
        var handler = new HttpClientHandler();
        var c = new HttpClient(handler);
        try
        {
            if (x < 0) c.BaseAddress = new Uri("not-absolute", UriKind.Relative);
            else if (x == 0) c.MaxResponseContentBufferSize = 0;
            else c.Timeout = TimeSpan.FromTicks(21474836480000L);
        }
        catch (ArgumentOutOfRangeException ex) { return Mix(x, ex.ParamName); }
        catch (ArgumentException ex) { return Mix(x ^ 101, ex.ParamName); }
        return 0;
    }

    public static int ClientNull(int x)
    {
        try
        {
            if (x < 0) return (int)new HttpClient(null).Timeout.Ticks;
            var h = new HttpClientHandler();
            h.CookieContainer = null;
        }
        catch (ArgumentNullException ex) { return Mix(x, ex.ParamName); }
        return 0;
    }

    public static int Dispose(int x)
    {
        var handler = new SocketsHttpHandler();
        var invoker = new HttpMessageInvoker(handler);
        invoker.Dispose();
        invoker.Dispose();
        try
        {
            if (x < 0) handler.UseCookies = false;
            else handler.ConnectTimeout = TimeSpan.FromTicks(10);
        }
        catch (ObjectDisposedException) { return x ^ 197; }
        return 0;
    }

    public static int ProxyPattern(int x)
    {
        string[] patterns = new string[1];
        patterns[0] = @"^https://site\.invalid$";
        var p = new WebProxy("origin.invalid", false, patterns);
        var target = new Uri(x < 0 ? "https://site.invalid/part" : "http://site.invalid/path");
        int h = p.IsBypassed(target) ? 37 : 19;
        return Mix(h, p.GetProxy(target).AbsoluteUri);
    }

    public static int ZeroAndInfinite(int x)
    {
        var s = new SocketsHttpHandler();
        s.ResponseDrainTimeout = TimeSpan.FromTicks(0);
        s.PooledConnectionLifetime = TimeSpan.MaxValue;
        s.ConnectTimeout = TimeSpan.FromTicks(-10000);
        s.KeepAlivePingDelay = TimeSpan.FromTicks(10000000);
        s.KeepAlivePingPolicy = HttpKeepAlivePingPolicy.WithActiveRequests;
        int h = (int)s.KeepAlivePingPolicy + (int)s.ResponseDrainTimeout.Ticks;
        h += (int)s.PooledConnectionLifetime.Ticks + (int)s.ConnectTimeout.Ticks;
        return unchecked(h * 31 + x + (int)s.KeepAlivePingDelay.Ticks);
    }

    public static int HandlerRange(int x)
    {
        var handler = new HttpClientHandler();
        try { handler.MaxRequestContentBufferSize = x < 0 ? -1 : 2147483648L; }
        catch (ArgumentOutOfRangeException ex) { return Mix(x, ex.ParamName); }
        return -1;
    }

    public static int DisposeClient(int x)
    {
        var handler = new SocketsHttpHandler();
        var client = new HttpClient(handler);
        client.Dispose();
        try
        {
            if (x < 0) client.Timeout = TimeSpan.FromTicks(10);
            else handler.AllowAutoRedirect = false;
        }
        catch (ObjectDisposedException) { return x ^ 179; }
        return -1;
    }

    public static int LeaveOpen(int x)
    {
        var handler = new HttpClientHandler();
        var invoker = new HttpMessageInvoker(handler, false);
        invoker.Dispose();
        handler.MaxRequestContentBufferSize = x & 15;
        handler.Dispose();
        try { handler.AutomaticDecompression = DecompressionMethods.GZip; }
        catch (ObjectDisposedException) { return x ^ 307; }
        return 0;
    }
}
