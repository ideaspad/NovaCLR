#nullable disable
using System;
using System.Net;
using System.Net.Sockets;

public static class IPAddressCases
{
    public static int Parse(int x)
    {
        string raw = x < 0 ? "0x7F.1" : x == 0 ? "192.0.2.21" : "010.0.0.1";
        IPAddress result = null;
        if (!IPAddress.TryParse(raw, out result) || result.AddressFamily != AddressFamily.InterNetwork) return -1;
        var b = result.GetAddressBytes();
        var other = new IPAddress(b);
        b[0] = 1;
        if (!other.Equals(result) || other.GetHashCode() != result.GetHashCode()) return -2;
        if (IPAddress.IsLoopback(result) != (x < 0)) return -3;
        if (x < 0 && !new IPAddress(0x0100007fL).Equals(result)) return -4;
        var mapped = result.MapToIPv6();
        if (!mapped.IsIPv4MappedToIPv6 || !mapped.MapToIPv4().Equals(result)) return -5;
        if (IPAddress.IsLoopback(mapped) != IPAddress.IsLoopback(result)) return -6;
        if (IPAddress.TryParse("256.0.0.1", out result) || result != null) return -7;
        if (IPAddress.TryParse((string)null, out result) || result != null) return -8;
        return x ^ (other.ToString().Length * 31 + mapped.ToString().Length);
    }

    public static int Scope(int x)
    {
        var a = IPAddress.Parse(x < 0 ? "[fe80::1%7]" : "2001:db8:0000:0:23:0:0:42");
        if (a.AddressFamily != AddressFamily.InterNetworkV6) return -1;
        if (x < 0 && (!a.IsIPv6LinkLocal || a.ScopeId != 7L)) return -2;
        if (x >= 0 && a.ToString() != "2001:db8::23:0:0:42") return -3;
        var b = new IPAddress(a.GetAddressBytes(), a.ScopeId);
        if (!b.Equals(a)) return -4;
        a.ScopeId = 31L;
        GC.Collect();
        if (b.Equals(a) || a.ScopeId != 31L) return -5;
        if (a.MapToIPv4().AddressFamily != AddressFamily.InterNetwork) return -6;
        if (!IPAddress.IsLoopback(IPAddress.Parse("::1"))) return -7;
        var uri = new Uri("https://[2001:db8::1]/");
        if (IPAddress.Parse(uri.DnsSafeHost).ToString() != "2001:db8::1") return -8;
        return x ^ a.ToString().Length;
    }

    public static int Categories(int x)
    {
        var a = IPAddress.Parse(x == 0 ? "ff02::1" : x < 0 ? "fec0::1234" : "fdff::1");
        int flags = a.IsIPv6SiteLocal ? 1 : 0;
        if (a.IsIPv6UniqueLocal) flags |= 2;
        if (a.IsIPv6Multicast) flags |= 4;
        if (IPAddress.Parse("2001::1").IsIPv6Teredo) flags |= 8;
        if (IPAddress.Parse("::ffff:127.0.0.1").IsIPv4MappedToIPv6) flags |= 16;
        return x ^ flags;
    }

    public static int Chars(int x)
    {
        ReadOnlySpan<char> input = (x == 0 ? "::1" : x < 0 ? "203.0.113.9" : "2001:db8::a").AsSpan();
        if (!IPAddress.IsValid(input) || IPAddress.IsValid("1::2::3".AsSpan())) return -1;
        if (!IPAddress.TryParse(input, out var a) || !a.Equals(IPAddress.Parse(input))) return -2;
        char[] buf = new char[48];
        if (!a.TryFormat(buf.AsSpan(2), out int n) || new string(buf, 2, n) != a.ToString()) return -3;
        if (a.TryFormat(buf.AsSpan(0, 1), out int small) || small != 0) return -4;
        return x ^ n;
    }

    public static int Bytes(int x)
    {
        var a = IPAddress.Parse(x < 0 ? "::ffff:192.0.2.1" : "192.0.2.11");
        var raw = new byte[64];
        Span<byte> target = raw.AsSpan(1, 60);
        if (!a.TryWriteBytes(target, out int n)) return -1;
        ReadOnlySpan<byte> source = raw.AsSpan(1, n);
        if (!a.Equals(new IPAddress(source))) return -2;
        if (n == 16 && !a.Equals(new IPAddress(source, 0L))) return -3;
        if (!a.TryFormat(target, out int used)) return -4;
        ReadOnlySpan<byte> utf8 = raw.AsSpan(1, used);
        if (!IPAddress.IsValidUtf8(utf8) || !IPAddress.Parse(utf8).Equals(a)) return -5;
        if (!IPAddress.TryParse(utf8, out var b) || !a.Equals(b)) return -6;
        if (a.TryWriteBytes(raw.AsSpan(0, 1), out int small) || small != 0) return -7;
        return x ^ (31 * used + n);
    }

    public static int Order(int x)
    {
        short s = (short)(x < 0 ? 0x1980 : 0x1234);
        int a = IPAddress.HostToNetworkOrder(x ^ 0x10203040);
        short b = IPAddress.HostToNetworkOrder(s);
        long c = IPAddress.HostToNetworkOrder(0x123456789ABCDEFL);
        if (IPAddress.NetworkToHostOrder(a) != (x ^ 0x10203040)) return -1;
        if (IPAddress.NetworkToHostOrder(b) != s) return -2;
        if (IPAddress.NetworkToHostOrder(c) != 0x123456789ABCDEFL) return -3;
        return a ^ b ^ (int)c;
    }

    public static int Errors(int x)
    {
        int flags = 0;
        try { _ = IPAddress.Parse((string)null); }
        catch (ArgumentNullException e) { if (e.ParamName == "ipString") flags |= 1; }
        try { _ = IPAddress.Parse(x < 0 ? "999.1.2.3" : "1::2::3"); }
        catch (FormatException) { flags |= 2; }
        try { _ = new IPAddress(-1L); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "newAddress") flags |= 4; }
        try { _ = new IPAddress(new byte[4], 0L); }
        catch (ArgumentException e) { if (e.ParamName == "address") flags |= 8; }
        try { _ = new IPAddress(new byte[16], -1L); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "scopeid") flags |= 16; }
        try { _ = IPAddress.IsLoopback(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "address") flags |= 32; }
        try { IPAddress.Parse("::1").ScopeId = -1L; }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "value") flags |= 64; }
        return x ^ flags;
    }
}
