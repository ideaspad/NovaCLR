using System;
using System.Net;
using System.Net.Http.Headers;
using System.Net.NetworkInformation;
using System.Net.Sockets;

public static class Network28Cases
{
    private static int Fold(string s, int x)
    {
        if (s == null) return x ^ 85;
        for (int i = 0; i < s.Length; ++i) x = unchecked(x * 37 + s[i]);
        return x;
    }

    public static int Linger(int x)
    {
        var first = new LingerOption(x < 0, x);
        var alias = first;
        int n = first.Enabled ? first.LingerTime : ~first.LingerTime;
        alias.Enabled = x > 0;
        first.LingerTime = x ^ 42;
        return n ^ (first.Enabled ? alias.LingerTime : ~alias.LingerTime);
    }

    public static int Multicast(int x)
    {
        var a = new MulticastOption(IPAddress.Loopback);
        if (!ReferenceEquals(a.LocalAddress, IPAddress.Any)) return -1;
        var b = new MulticastOption(IPAddress.Any, x & 0xffffff);
        if (b.LocalAddress != null) return -2;
        var c = new MulticastOption(a.Group, IPAddress.IPv6Loopback);
        a.Group = c.LocalAddress;
        c.InterfaceIndex = b.InterfaceIndex;
        b.LocalAddress = a.Group;
        return c.LocalAddress == null && ReferenceEquals(b.LocalAddress, IPAddress.IPv6Loopback)
            ? c.InterfaceIndex ^ b.InterfaceIndex : -3;
    }

    public static int ResetLocal(int x)
    {
        var a = new MulticastOption(IPAddress.Any, 27);
        a.LocalAddress = null;
        return a.LocalAddress == null ? a.InterfaceIndex ^ x : -1;
    }

    public static int Index(int x)
    {
        var a = new MulticastOption(IPAddress.Loopback, 12);
        try { a.InterfaceIndex = x < 0 ? -1 : 0x1000000; }
        catch (ArgumentOutOfRangeException e) { return Fold(e.ParamName, a.InterfaceIndex ^ x); }
        return -1;
    }

    public static int BadGroup(int x)
    {
        try { _ = new MulticastOption(x < 0 ? null : IPAddress.Any, (IPAddress)null); }
        catch (ArgumentNullException e) { return Fold(e.ParamName, x); }
        return -1;
    }

    public static int V6(int x)
    {
        var a = new IPv6MulticastOption(IPAddress.IPv6Any);
        var b = new IPv6MulticastOption(IPAddress.Loopback, (long)(uint)x);
        int initial = (int)a.InterfaceIndex;
        a.Group = b.Group;
        a.InterfaceIndex = b.InterfaceIndex;
        return ReferenceEquals(a.Group, IPAddress.Loopback) ? initial ^ (int)a.InterfaceIndex : -2;
    }

    public static int V6Range(int x)
    {
        try { _ = new IPv6MulticastOption(IPAddress.IPv6Any, x < 0 ? -1L : 4294967296L); }
        catch (ArgumentOutOfRangeException e) { return Fold(e.ParamName, x); }
        return -1;
    }

    public static int Defaults(int x)
    {
        var a = new PingOptions();
        int n = a.DontFragment ? -a.Ttl : a.Ttl;
        var b = new PingOptions((x & 1023) + 1, x < 0);
        a.Ttl = b.Ttl;
        a.DontFragment = b.DontFragment;
        return n ^ (a.DontFragment ? -a.Ttl : a.Ttl);
    }

    public static int InvalidTtl(int x)
    {
        var a = new PingOptions();
        try
        {
            if (x < 0) _ = new PingOptions(x, false);
            else a.Ttl = 0;
        }
        catch (ArgumentOutOfRangeException e) { return Fold(e.ParamName, a.Ttl ^ x); }
        return -1;
    }

    public static int Product(int x)
    {
        var first = new ProductHeaderValue("Example");
        var second = new ProductHeaderValue(first.Name, x > 0 ? "2.0-rc" : "");
        return Fold(second.Name, Fold(second.Version, Fold(first.Version, x)));
    }

    public static int Scheme(int x)
    {
        var first = new AuthenticationHeaderValue("Example");
        var second = new AuthenticationHeaderValue(first.Scheme, x < 0 ? "a b" : "");
        return Fold(second.Scheme, Fold(second.Parameter, Fold(first.Parameter, x)));
    }

    public static int Pair(int x)
    {
        var first = new NameValueHeaderValue("abc");
        var second = new NameValueHeaderValue(first.Name, x > 0 ? "a=b" : "a b");
        first.Value = second.Value;
        return Fold(first.Value, Fold(second.Name, x));
    }

    public static int BadName(int x)
    {
        try { _ = new AuthenticationHeaderValue(x == 0 ? null : x < 0 ? "" : "a b"); }
        catch (ArgumentNullException e) { return Fold(e.ParamName, 17); }
        catch (ArgumentException e) { return Fold(e.ParamName, 23); }
        catch (FormatException) { return x ^ 45; }
        return -1;
    }

    public static int BadParameter(int x)
    {
        var a = new NameValueHeaderValue("item", "preserved");
        try { a.Value = x < 0 ? " x" : x > 0 ? "x " : "a\r\nb"; }
        catch (FormatException) { return Fold(a.Value, x); }
        return -1;
    }
}
