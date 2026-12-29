#pragma warning disable CS0618, SYSLIB0013
using System;
using System.Net;

public static class Network23Cases
{
    private static int Fold(string text, int x)
    {
        for (int i = 0; i < text.Length; i++) x = unchecked(x * 31 + text[i]);
        return x;
    }

    public static int Schemes(int x)
    {
        x = Fold(Uri.UriSchemeFile, Fold(Uri.UriSchemeFtp, Fold(Uri.UriSchemeFtps, x)));
        x = Fold(Uri.UriSchemeSftp, Fold(Uri.UriSchemeGopher, Fold(Uri.UriSchemeSsh, x)));
        x = Fold(Uri.UriSchemeWs, Fold(Uri.UriSchemeWss, Fold(Uri.UriSchemeTelnet, x)));
        return Fold(Uri.UriSchemeMailto, Fold(Uri.UriSchemeNews, Fold(Uri.UriSchemeNntp, x)));
    }

    public static int Endpoints(int x)
    {
        string scheme = x < 0 ? Uri.UriSchemeHttps : Uri.UriSchemeHttp;
        if (!ReferenceEquals(Uri.UriSchemeHttp, "http")) return -1;
        var endpoint = new Uri(scheme + Uri.SchemeDelimiter + "example.org");
        return Fold(Uri.UriSchemeNetTcp, Fold(Uri.UriSchemeNetPipe, endpoint.Port + x));
    }

    public static int V4Fields(int x)
    {
        if (!ReferenceEquals(IPAddress.Broadcast, IPAddress.None)) return -1;
        var loop = IPAddress.Loopback;
        if (!IPAddress.IsLoopback(loop) || IPAddress.IsLoopback(IPAddress.Any)) return -2;
        return Fold(loop.ToString(), x) ^ (int)IPAddress.Broadcast.Address ^ (int)IPAddress.Any.Address;
    }

    public static int V6Fields(int x)
    {
        if (!ReferenceEquals(IPAddress.IPv6Any, IPAddress.IPv6None)) return -1;
        var loop = IPAddress.IPv6Loopback;
        if (!IPAddress.IsLoopback(loop) || IPAddress.IsLoopback(IPAddress.IPv6None)) return -2;
        return Fold(IPAddress.IPv6Any.ToString(), Fold(loop.ToString(), x));
    }

    public static int Address(int x)
    {
        var address = new IPAddress(1L);
        address.Address = ((long)x << 32) | (long)(uint)(x ^ 0x7f000001);
        return Fold(address.ToString(), x) ^ (int)(address.Address >> 8);
    }

    public static int Forms(int x)
    {
        string input = x < 0 ? "a !*()'~-._+:,/?%#@$^" : "é 中文+\U0001F600";
        var encoded = WebUtility.UrlEncode(input);
        if (WebUtility.UrlDecode(encoded) != input) return -1;
        return Fold(encoded, x);
    }

    public static int FormDecode(int x)
    {
        string input = x == 0 ? "x%2+%zz%41" : (x < 0 ? "%fe+%C3%a9%2B" : "文%20字%00");
        if (WebUtility.UrlDecode(null) != null || WebUtility.UrlEncode(null) != null) return -1;
        return Fold(WebUtility.UrlDecode(input), x);
    }

    public static int FormBytes(int x)
    {
        byte[] input = new byte[6];
        input[1] = 32;
        input[2] = 43;
        input[3] = (byte)x;
        input[4] = 255;
        byte[] encoded = WebUtility.UrlEncodeToBytes(input, 1, 4);
        byte[] raw = WebUtility.UrlDecodeToBytes(encoded, 0, encoded.Length);
        int value = 0;
        for (int i = 0; i < raw.Length; i++) value = value * 31 + raw[i];
        return value ^ encoded.Length;
    }

    public static int FormBounds(int x)
    {
        if (WebUtility.UrlDecodeToBytes(null, x, 0) != null) return -1;
        try { WebUtility.UrlEncodeToBytes(new byte[1], 1, 1); }
        catch (ArgumentOutOfRangeException ex) { return Fold(ex.ParamName, x); }
        return 0;
    }
}
