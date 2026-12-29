using System;
using System.Net;
using System.Net.Sockets;

public static class Network25Cases
{
    private static int Fold(string text, int x)
    {
        for (int i = 0; i < text.Length; i++) x = unchecked(x * 31 + text[i]);
        return x;
    }

    public static int Number(int x)
    {
        var end = new IPEndPoint((long)(uint)x, x & 65535);
        return Fold(end.ToString(), end.Port ^ (int)end.AddressFamily);
    }

    public static int Replace(int x)
    {
        var ip = x < 0 ? IPAddress.Loopback : IPAddress.IPv6Any;
        var end = new IPEndPoint(ip, 21);
        if (!ReferenceEquals(ip, end.Address)) return -1;
        var other = end;
        end.Address = IPAddress.Parse(x < 0 ? "fe80::1%2" : "192.168.2.1");
        other.Port = x & 65535;
        return Fold(other.Address.ToString(), Fold(end.ToString(), (int)end.AddressFamily ^ end.Port));
    }

    public static int Parse(int x)
    {
        var ip = IPEndPoint.Parse(x == 0 ? "::1" : x > 0 ? "[fe80::1%7]:77" : "127.1:65535");
        return Fold(ip.ToString(), ip.Port ^ (int)ip.AddressFamily);
    }

    public static int ParseSpan(int x)
    {
        string input = x < 0 ? "_[::1]:80" : "_192.168.1.1:123";
        return Fold(IPEndPoint.Parse(input.AsSpan(1)).ToString(), x);
    }

    public static int TryParse(int x)
    {
        string input = x == 0 ? "192.168.0.1" : x < 0 ? "[::1]:80" : "127.1:65536";
        if (!IPEndPoint.TryParse(input, out var end)) return end == null ? x : -1;
        int value = Fold(end.ToString(), x);
        if (IPEndPoint.TryParse("bad", out end) || end != null) return -2;
        return value;
    }

    public static int TrySpan(int x)
    {
        string input = x < 0 ? "x[::1]:65535" : "x127.0.0.1:+1";
        return IPEndPoint.TryParse(input.AsSpan(1), out var end) ? end.Port ^ x : end == null ? 4 : -1;
    }

    public static int BadText(int x)
    {
        try { _ = IPEndPoint.Parse(x < 0 ? "[::1]:" : "192.0.2.1:70000"); }
        catch (FormatException) { return x ^ 123; }
        return -1;
    }

    public static int PortRange(int x)
    {
        var end = new IPEndPoint(1L, 42);
        try { end.Port = x < 0 ? -1 : 65536; }
        catch (ArgumentOutOfRangeException e) { return Fold(e.ParamName, end.Port ^ x); }
        return -1;
    }

    public static int NullAddress(int x)
    {
        try { _ = new IPEndPoint(null, x); }
        catch (ArgumentNullException e) { return Fold(e.ParamName, x); }
        return -1;
    }

    public static int Dns(int x)
    {
        var first = new DnsEndPoint("Example.org", 80);
        var second = new DnsEndPoint("Other.net", x & 65535, x < 0 ? AddressFamily.InterNetwork : AddressFamily.InterNetworkV6);
        return Fold(first.ToString(), Fold(second.ToString(), Fold(first.Host, second.Port ^ (int)second.AddressFamily)));
    }

    public static int DnsErrors(int x)
    {
        try { _ = new DnsEndPoint(x < 0 ? "" : "a", 2, AddressFamily.Unix); }
        catch (ArgumentException e) { return Fold(e.ParamName, x); }
        return -1;
    }

    public static int Equal(int x)
    {
        var a = new IPEndPoint(IPAddress.Loopback, x & 65535);
        var b = new IPEndPoint(IPAddress.Parse("127.0.0.1"), x & 65535);
        if (!a.Equals(b) || a.GetHashCode() != b.GetHashCode()) return -1;
        var d = new DnsEndPoint("Abc", 22);
        var e = new DnsEndPoint("abc", 22);
        if (!d.Equals(e) || e.GetHashCode() != d.GetHashCode()) return -2;
        b.Port = 9;
        return a.Equals(b) ? x : ~x;
    }
}
