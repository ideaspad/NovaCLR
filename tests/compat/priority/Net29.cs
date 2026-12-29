using System;
using System.Net;
using System.Net.Http;
using System.Net.Http.Headers;
using System.Net.Security;
using System.Net.WebSockets;

public static class Net29Cases
{
    private static int Mix(int x, string s)
    {
        if (s == null) return x ^ 43;
        for (int i = 0; i < s.Length; ++i) x = unchecked(x * 31 + s[i]);
        return x ^ 47;
    }

    private static int Mix(int x, int n) => unchecked(x * 31 + n);
    private static int Mix(int x, bool flag) => Mix(x, flag ? 1 : 0);

    public static int Cache(int x)
    {
        var options = new CacheControlHeaderValue();
        var alias = options;
        int result = x;
        result = Mix(result, options.NoCache);
        result = Mix(result, options.NoStore);
        result = Mix(result, options.MaxStale);
        result = Mix(result, options.NoTransform);
        result = Mix(result, options.OnlyIfCached);
        result = Mix(result, options.Public);
        result = Mix(result, options.Private);
        result = Mix(result, options.MustRevalidate);
        result = Mix(result, options.ProxyRevalidate);
        alias.NoCache = (x & 1) != 0;
        alias.NoStore = (x & 2) != 0;
        alias.MaxStale = (x & 4) != 0;
        alias.NoTransform = (x & 8) != 0;
        alias.OnlyIfCached = (x & 16) != 0;
        alias.Public = (x & 32) != 0;
        alias.Private = (x & 64) != 0;
        alias.MustRevalidate = (x & 128) != 0;
        alias.ProxyRevalidate = (x & 256) != 0;
        result = Mix(result, options.NoCache);
        result = Mix(result, options.NoStore);
        result = Mix(result, options.MaxStale);
        result = Mix(result, options.NoTransform);
        result = Mix(result, options.OnlyIfCached);
        result = Mix(result, options.Public);
        result = Mix(result, options.Private);
        result = Mix(result, options.MustRevalidate);
        result = Mix(result, options.ProxyRevalidate);
        return result;
    }

    public static int ClientSsl(int x)
    {
        var options = new SslClientAuthenticationOptions();
        var alias = options;
        int result = x;
        result = Mix(result, options.AllowRenegotiation);
        result = Mix(result, options.AllowTlsResume);
        result = Mix(result, options.AllowRsaPssPadding);
        result = Mix(result, options.AllowRsaPkcs1Padding);
        result = Mix(result, options.TargetHost);
        alias.AllowRenegotiation = (x & 1) == 0;
        alias.AllowTlsResume = (x & 2) == 0;
        alias.AllowRsaPssPadding = (x & 4) == 0;
        alias.AllowRsaPkcs1Padding = (x & 8) == 0;
        alias.TargetHost = x == 0 ? null : "v2-rc";
        result = Mix(result, options.AllowRenegotiation);
        result = Mix(result, options.AllowTlsResume);
        result = Mix(result, options.AllowRsaPssPadding);
        result = Mix(result, options.AllowRsaPkcs1Padding);
        result = Mix(result, options.TargetHost);
        return result;
    }

    public static int ServerSsl(int x)
    {
        var options = new SslServerAuthenticationOptions();
        var alias = options;
        int result = x;
        result = Mix(result, options.AllowRenegotiation);
        result = Mix(result, options.AllowTlsResume);
        result = Mix(result, options.AllowRsaPssPadding);
        result = Mix(result, options.AllowRsaPkcs1Padding);
        result = Mix(result, options.ClientCertificateRequired);
        alias.AllowRenegotiation = (x & 1) != 0;
        alias.AllowTlsResume = (x & 2) == 0;
        alias.AllowRsaPssPadding = (x & 4) == 0;
        alias.AllowRsaPkcs1Padding = (x & 8) == 0;
        alias.ClientCertificateRequired = (x & 16) != 0;
        result = Mix(result, options.AllowRenegotiation);
        result = Mix(result, options.AllowTlsResume);
        result = Mix(result, options.AllowRsaPssPadding);
        result = Mix(result, options.AllowRsaPkcs1Padding);
        result = Mix(result, options.ClientCertificateRequired);
        return result;
    }

    public static int ClientAuth(int x)
    {
        var options = new NegotiateAuthenticationClientOptions();
        var alias = options;
        int result = x;
        result = Mix(result, options.Package);
        result = Mix(result, options.TargetName);
        result = Mix(result, options.RequireMutualAuthentication);
        alias.Package = x == 0 ? null : "v2-rc";
        alias.TargetName = x == 0 ? null : "v2-rc";
        alias.RequireMutualAuthentication = (x & 4) != 0;
        result = Mix(result, options.Package);
        result = Mix(result, options.TargetName);
        result = Mix(result, options.RequireMutualAuthentication);
        return result;
    }

    public static int ServerAuth(int x)
    {
        var options = new NegotiateAuthenticationServerOptions();
        var alias = options;
        int result = x;
        result = Mix(result, options.Package);
        alias.Package = x == 0 ? null : "v2-rc";
        result = Mix(result, options.Package);
        return result;
    }

    public static int Deflate(int x)
    {
        var options = new WebSocketDeflateOptions();
        var alias = options;
        int result = x;
        result = Mix(result, options.ClientMaxWindowBits);
        result = Mix(result, options.ServerMaxWindowBits);
        result = Mix(result, options.ClientContextTakeover);
        result = Mix(result, options.ServerContextTakeover);
        alias.ClientMaxWindowBits = 9;
        alias.ServerMaxWindowBits = 12;
        alias.ClientContextTakeover = (x & 4) == 0;
        alias.ServerContextTakeover = (x & 8) == 0;
        result = Mix(result, options.ClientMaxWindowBits);
        result = Mix(result, options.ServerMaxWindowBits);
        result = Mix(result, options.ClientContextTakeover);
        result = Mix(result, options.ServerContextTakeover);
        return result;
    }

    public static int Creation(int x)
    {
        var options = new WebSocketCreationOptions();
        var alias = options;
        int result = x;
        result = Mix(result, options.IsServer);
        result = Mix(result, options.SubProtocol);
        alias.IsServer = (x & 1) != 0;
        alias.SubProtocol = x == 0 ? null : "v2-rc";
        result = Mix(result, options.IsServer);
        result = Mix(result, options.SubProtocol);
        return result;
    }

    public static int HostEntry(int x)
    {
        var options = new IPHostEntry();
        var alias = options;
        int result = x;
        result = Mix(result, options.HostName);
        alias.HostName = x == 0 ? null : "v2-rc";
        result = Mix(result, options.HostName);
        return result;
    }

    public static int Jar(int x)
    {
        var options = new CookieContainer();
        var alias = options;
        int result = x;
        result = Mix(result, options.Capacity);
        result = Mix(result, options.PerDomainCapacity);
        result = Mix(result, options.MaxCookieSize);
        result = Mix(result, options.Count);
        alias.Capacity = 900;
        alias.PerDomainCapacity = 40;
        alias.MaxCookieSize = (x & 7) + 3;
        result = Mix(result, options.Capacity);
        result = Mix(result, options.PerDomainCapacity);
        result = Mix(result, options.MaxCookieSize);
        return result;
    }

    public static int CookieValue(int x)
    {
        var options = new Cookie();
        var alias = options;
        int result = x;
        result = Mix(result, options.Comment);
        result = Mix(result, options.Domain);
        result = Mix(result, options.Path);
        result = Mix(result, options.Value);
        result = Mix(result, options.Discard);
        result = Mix(result, options.HttpOnly);
        result = Mix(result, options.Secure);
        result = Mix(result, options.Version);
        alias.Comment = x == 0 ? null : "v2-rc";
        alias.Domain = x == 0 ? null : "v2-rc";
        alias.Path = x == 0 ? null : "v2-rc";
        alias.Value = x == 0 ? null : "v2-rc";
        alias.Discard = (x & 16) != 0;
        alias.HttpOnly = (x & 32) != 0;
        alias.Secure = (x & 64) != 0;
        alias.Version = (x & 7) + 8;
        result = Mix(result, options.Comment);
        result = Mix(result, options.Domain);
        result = Mix(result, options.Path);
        result = Mix(result, options.Value);
        result = Mix(result, options.Discard);
        result = Mix(result, options.HttpOnly);
        result = Mix(result, options.Secure);
        result = Mix(result, options.Version);
        return result;
    }

    public static int Reply(int x)
    {
        var options = new HttpResponseMessage();
        var alias = options;
        int result = x;
        result = Mix(result, options.ReasonPhrase);
        result = Mix(result, options.IsSuccessStatusCode);
        alias.ReasonPhrase = x == 0 ? null : "v2-rc";
        result = Mix(result, options.ReasonPhrase);
        return result;
    }

    public static int HttpClientConfig(int x)
    {
        var options = new HttpClientHandler();
        var alias = options;
        int result = x;
        result = Mix(result, options.UseCookies);
        result = Mix(result, options.UseProxy);
        result = Mix(result, options.PreAuthenticate);
        result = Mix(result, options.AllowAutoRedirect);
        result = Mix(result, options.MaxAutomaticRedirections);
        result = Mix(result, options.MaxConnectionsPerServer);
        result = Mix(result, options.MaxResponseHeadersLength);
        result = Mix(result, options.SupportsAutomaticDecompression);
        result = Mix(result, options.SupportsProxy);
        result = Mix(result, options.SupportsRedirectConfiguration);
        alias.UseCookies = (x & 1) == 0;
        alias.UseProxy = (x & 2) == 0;
        alias.PreAuthenticate = (x & 4) != 0;
        alias.AllowAutoRedirect = (x & 8) == 0;
        alias.MaxAutomaticRedirections = (x & 7) + 5;
        alias.MaxConnectionsPerServer = (x & 7) + 6;
        alias.MaxResponseHeadersLength = (x & 7) + 7;
        result = Mix(result, options.UseCookies);
        result = Mix(result, options.UseProxy);
        result = Mix(result, options.PreAuthenticate);
        result = Mix(result, options.AllowAutoRedirect);
        result = Mix(result, options.MaxAutomaticRedirections);
        result = Mix(result, options.MaxConnectionsPerServer);
        result = Mix(result, options.MaxResponseHeadersLength);
        return result;
    }

    public static int SocketsConfig(int x)
    {
        var options = new SocketsHttpHandler();
        var alias = options;
        int result = x;
        result = Mix(result, options.UseCookies);
        result = Mix(result, options.UseProxy);
        result = Mix(result, options.PreAuthenticate);
        result = Mix(result, options.AllowAutoRedirect);
        result = Mix(result, options.MaxAutomaticRedirections);
        result = Mix(result, options.MaxConnectionsPerServer);
        result = Mix(result, options.MaxResponseHeadersLength);
        result = Mix(result, options.MaxResponseDrainSize);
        result = Mix(result, options.InitialHttp2StreamWindowSize);
        result = Mix(result, options.EnableMultipleHttp2Connections);
        result = Mix(result, options.EnableMultipleHttp3Connections);
        alias.UseCookies = (x & 1) == 0;
        alias.UseProxy = (x & 2) == 0;
        alias.PreAuthenticate = (x & 4) != 0;
        alias.AllowAutoRedirect = (x & 8) == 0;
        alias.MaxAutomaticRedirections = (x & 7) + 5;
        alias.MaxConnectionsPerServer = (x & 7) + 6;
        alias.MaxResponseHeadersLength = (x & 7) + 7;
        alias.MaxResponseDrainSize = (x & 7) + 8;
        alias.InitialHttp2StreamWindowSize = 131072;
        alias.EnableMultipleHttp2Connections = (x & 512) != 0;
        alias.EnableMultipleHttp3Connections = (x & 1024) != 0;
        result = Mix(result, options.UseCookies);
        result = Mix(result, options.UseProxy);
        result = Mix(result, options.PreAuthenticate);
        result = Mix(result, options.AllowAutoRedirect);
        result = Mix(result, options.MaxAutomaticRedirections);
        result = Mix(result, options.MaxConnectionsPerServer);
        result = Mix(result, options.MaxResponseHeadersLength);
        result = Mix(result, options.MaxResponseDrainSize);
        result = Mix(result, options.InitialHttp2StreamWindowSize);
        result = Mix(result, options.EnableMultipleHttp2Connections);
        result = Mix(result, options.EnableMultipleHttp3Connections);
        return result;
    }

    public static int Limits(int x)
    {
        var small = new CookieContainer(1);
        var large = new CookieContainer(44, int.MaxValue, 50);
        large.Capacity = 4;
        int result = Mix(x, small.PerDomainCapacity);
        try { large.PerDomainCapacity = x < 0 ? x : 5; }
        catch (ArgumentOutOfRangeException e) { result = Mix(result, e.ParamName); }
        return Mix(Mix(result, large.Capacity), large.PerDomainCapacity);
    }

    public static int BadCompression(int x)
    {
        var value = new WebSocketDeflateOptions();
        try { value.ClientMaxWindowBits = x < 0 ? 8 : 16; }
        catch (ArgumentOutOfRangeException e) { return Mix(x, e.ParamName) ^ value.ClientMaxWindowBits; }
        return -1;
    }

    public static int BadProtocol(int x)
    {
        var value = new WebSocketCreationOptions { SubProtocol = "valid" };
        try { value.SubProtocol = x < 0 ? "a b" : ""; }
        catch (ArgumentException e) { return Mix(Mix(x, e.ParamName), value.SubProtocol); }
        return -1;
    }

    public static int BadReply(int x)
    {
        var reply = new HttpResponseMessage();
        try { reply.ReasonPhrase = x < 0 ? "a\rb" : "a\nb"; }
        catch (FormatException) { return Mix(x, reply.ReasonPhrase); }
        return -1;
    }
}
