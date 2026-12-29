using System;
using System.Net;
using System.Net.NetworkInformation;
using System.Net.Sockets;

public static class Endpoints32Cases
{
    private static int Mix(int h, string s)
    {
        if (s == null) return h ^ 127;
        for (int i = 0; i < s.Length; ++i) h = unchecked(h * 31 + s[i]);
        return h ^ 41;
    }

    public static int Capacity(int x)
    {
        var f = x < 0 ? AddressFamily.InterNetworkV6 : AddressFamily.InterNetwork;
        var a = new SocketAddress(f);
        var b = new SocketAddress(f, 9);
        int h = SocketAddress.GetMaximumAddressSize(f) * 31 + a.Size + (int)a.Family;
        h = h * 31 + SocketAddress.GetMaximumAddressSize(AddressFamily.Unix);
        h = h * 31 + SocketAddress.GetMaximumAddressSize(AddressFamily.Unspecified);
        b[2] = (byte)x;
        b[8] = 111;
        b.Size = 5;
        h = Mix(h + b[2], b.ToString());
        b.Size = 9;
        return Mix(h + b[8], b.ToString());
    }

    public static int Family(int x)
    {
        var a = new SocketAddress(AddressFamily.InterNetwork, 8);
        a[0] = x < 0 ? (byte)23 : (byte)1;
        a[1] = 0;
        int h = Mix((int)a.Family, a.ToString());
        a.Size = 1;
        return Mix(h + (int)a.Family, a.ToString());
    }

    public static int Buffer(int x)
    {
        var a = new SocketAddress(AddressFamily.InterNetwork);
        a.Size = 6;
        Memory<byte> memory = a.Buffer;
        var span = memory.Span;
        span[2] = (byte)x;
        span[7] = 123;
        int h = memory.Length * 31 + a[2];
        a.Size = 8;
        a[3] = 100;
        return h * 31 + a[7] + span[3];
    }

    public static int Equality(int x)
    {
        var a = new SocketAddress(AddressFamily.InterNetwork);
        var b = new SocketAddress(AddressFamily.InterNetwork, 16);
        int h = a.Equals(b) && a.GetHashCode() == b.GetHashCode() ? 1 : 0;
        b[5] = (byte)(x | 1);
        h = h * 31 + (a.Equals(b) ? 1 : 0);
        a[5] = b[5];
        h = h * 31 + (a.Equals(b) ? 1 : 0);
        b.Size = 3;
        return h * 31 + (a.Equals(b) ? 1 : 0);
    }

    public static int BadSize(int x)
    {
        try
        {
            var a = new SocketAddress(AddressFamily.Unspecified, x < 0 ? 1 : 3);
            a.Size = 4 + (x & 7);
            return a.Size;
        }
        catch (ArgumentOutOfRangeException ex) { return Mix(x, ex.ParamName); }
    }

    public static int BadIndex(int x)
    {
        var a = new SocketAddress(AddressFamily.InterNetwork, 5);
        a.Size = 3;
        try
        {
            if (x < 0) return a[x];
            a[3] = (byte)x;
        }
        catch (IndexOutOfRangeException) { return x ^ 359; }
        return 0;
    }

    public static int Serialize4(int x)
    {
        var ep = new IPEndPoint(IPAddress.Parse("192.0.2.1"), x & 65535);
        var a = ep.Serialize();
        int h = Mix(a.Size + (int)a.Family, a.ToString());
        a[7] = (byte)(x | 1);
        var copy = ep.Create(a);
        return Mix(Mix(h, copy.ToString()), ep.ToString());
    }

    public static int Serialize6(int x)
    {
        EndPoint ep = new IPEndPoint(IPAddress.Parse("fe80::1234%7"), x & 65535);
        var a = ep.Serialize();
        int h = Mix(a.Size + (int)a.Family, a.ToString());
        a[24] = (byte)x;
        a[2] = 255;
        var copy = ep.Create(a);
        return Mix(Mix(h + (int)copy.AddressFamily, copy.ToString()), ep.ToString());
    }

    public static int Mismatch(int x)
    {
        var ep = new IPEndPoint(IPAddress.Loopback, 7);
        var socket = new SocketAddress(AddressFamily.InterNetworkV6);
        socket[23] = (byte)x;
        int h = Mix(x, ep.Create(socket).ToString());
        try
        {
            var wrong = new SocketAddress(AddressFamily.Unix);
            return Mix(h, ep.Create(wrong).ToString());
        }
        catch (ArgumentException ex) { return Mix(h, ex.ParamName); }
    }

    public static int Short(int x)
    {
        var ep = new IPEndPoint(IPAddress.IPv6Loopback, 7);
        try
        {
            if (x < 0) return Mix(x, ep.Create(null).ToString());
            return Mix(x, ep.Create(new SocketAddress(AddressFamily.InterNetwork)).ToString());
        }
        catch (ArgumentNullException ex) { return Mix(x ^ 7, ex.ParamName); }
        catch (ArgumentException ex) { return Mix(x, ex.ParamName); }
    }

    public static int Domain(int x)
    {
        var path = x < 0 ? "local/caf\u00e9" : "sample.sock";
        var ep = new UnixDomainSocketEndPoint(path);
        var a = ep.Serialize();
        int h = Mix(a.Size + (int)ep.AddressFamily, ep.ToString());
        h = Mix(h + a[2] + a[3], ep.Create(a).ToString());
        a[2] = 90;
        return Mix(h, ep.Create(a).ToString());
    }

    public static int Abstract(int x)
    {
        var name = x < 0 ? "\0first" : "\0next";
        var ep = new UnixDomainSocketEndPoint(name);
        var same = new UnixDomainSocketEndPoint(name);
        var a = ep.Serialize();
        int h = Mix((int)a.Family + a[2] + a[3], ep.ToString());
        h += ep.Equals(same) && ep.GetHashCode() == same.GetHashCode() ? 17 : 0;
        return Mix(h, ep.Create(a).ToString());
    }


    public static int Prefix4(int x)
    {
        var ip = IPAddress.Parse("192.0.2.191");
        var v = new IPNetwork(ip, x < 0 ? 25 : 24);
        int h = Mix(v.PrefixLength, v.BaseAddress.ToString());
        h = Mix(h, v.ToString());
        h = h * 31 + (v.Contains(IPAddress.Parse("192.0.2.1")) ? 1 : 0);
        h = h * 31 + (v.Contains(IPAddress.Parse("::ffff:192.0.2.200")) ? 1 : 0);
        h = h * 31 + (v.Contains(IPAddress.IPv6Loopback) ? 1 : 0);
        return Mix(h, ip.ToString());
    }

    public static int Prefix6(int x)
    {
        var ip = IPAddress.Parse(x < 0 ? "fe80::%2" : "fe80::1234%7");
        var local = new IPNetwork(ip, 64);
        var same = IPNetwork.Parse("fe80::%2/64");
        int h = Mix(local.PrefixLength, local.ToString());
        h = h * 31 + (local.Contains(IPAddress.Parse("fe80::1%9")) ? 1 : 0);
        h = h * 31 + (local.Contains(IPAddress.Loopback) ? 1 : 0);
        return h * 31 + (same.Equals(local) ? 1 : 0);
    }

    public static int PrefixEquality(int x)
    {
        var first = IPNetwork.Parse("192.0.2.255/24");
        var second = IPNetwork.Parse("192.0.2.0/24");
        var third = IPNetwork.Parse(x < 0 ? "192.0.2.0/25" : "192.0.2.1/24");
        int h = first.Equals(second) && first.GetHashCode() == second.GetHashCode() ? 17 : 0;
        h = h * 31 + (second == third ? 3 : 5);
        return h * 31 + (first != third ? 7 : 11);
    }

    public static int PrefixDefault(int x)
    {
        IPNetwork value = default;
        int h = Mix(Mix(x, value.ToString()), value.BaseAddress.ToString());
        if (value.Contains(IPAddress.Loopback)) h ^= 317;
        if (value.Contains(IPAddress.IPv6Loopback)) h ^= 173;
        return h + value.PrefixLength;
    }

    public static int PrefixParse(int x)
    {
        string input = x < 0 ? "10.17.42.1/08" : "2001:db8:abcd:1234::1/57";
        var network = IPNetwork.Parse(input);
        int h = Mix(x, network.ToString());
        bool ok = IPNetwork.TryParse(x < 0 ? "10.5.6.7/8" : "::/129", out var other);
        return Mix(h + (ok ? 123 : 456), other.ToString());
    }

    public static int PrefixChars(int x)
    {
        string input = x < 0 ? "#192.0.2.90/28" : "#2001:db8::1/48";
        var parsed = IPNetwork.Parse(input.AsSpan(1));
        int h = Mix(parsed.PrefixLength, parsed.ToString());
        if (IPNetwork.TryParse(input.AsSpan(x < 0 ? 0 : 1), out var second)) h ^= 173;
        return Mix(h, second.ToString());
    }

    public static int PrefixBytes(int x)
    {
        string input = x < 0 ? "#192.0.2.90/28" : "#2001:db8::1/48";
        var bytes = new byte[input.Length];
        for (int i = 0; i < bytes.Length; ++i) bytes[i] = (byte)input[i];
        ReadOnlySpan<byte> span = bytes;
        var parsed = IPNetwork.Parse(span.Slice(1));
        int h = Mix(parsed.PrefixLength, parsed.ToString());
        if (IPNetwork.TryParse(span.Slice(x < 0 ? 0 : 1), out var second)) h ^= 173;
        return Mix(h, second.ToString());
    }

    public static int PrefixCharFormat(int x)
    {
        var net = IPNetwork.Parse("2001:db8::1/48");
        char[] chars = new char[32];
        chars[1] = '!';
        Span<char> span = chars;
        bool ok = net.TryFormat(span.Slice(1, x < 0 ? 4 : 31), out int count);
        int h = (ok ? 17 : 0) + count;
        for (int i = 0; i < chars.Length; ++i) h = unchecked(h * 31 + chars[i]);
        return h;
    }

    public static int PrefixByteFormat(int x)
    {
        var net = IPNetwork.Parse("192.0.2.33/24");
        byte[] bytes = new byte[32];
        bytes[1] = 111;
        Span<byte> span = bytes;
        bool ok = net.TryFormat(span.Slice(1, x < 0 ? 4 : 31), out int count);
        int h = (ok ? 17 : 0) + count;
        for (int i = 0; i < bytes.Length; ++i) h = unchecked(h * 31 + bytes[i]);
        return h;
    }

    public static int InvalidPrefix(int x)
    {
        try
        {
            var ip = x == 0 ? null : x < 0 ? IPAddress.Any : IPAddress.IPv6Any;
            return new IPNetwork(ip, x < 0 ? -1 : 129).PrefixLength;
        }
        catch (ArgumentNullException ex) { return Mix(x, ex.ParamName); }
        catch (ArgumentOutOfRangeException ex) { return Mix(x ^ 173, ex.ParamName); }
    }

    public static int InvalidLiteral(int x)
    {
        try
        {
            string input = x == 0 ? null : x < 0 ? "10.0.0.1/+8" : "::/129";
            return IPNetwork.Parse(input).PrefixLength;
        }
        catch (ArgumentNullException ex) { return Mix(x, ex.ParamName); }
        catch (FormatException) { return x ^ 173; }
    }

    public static int NullMember(int x)
    {
        var net = IPNetwork.Parse(x < 0 ? "0.0.0.0/0" : "::/0");
        try { return net.Contains(null) ? 1 : 0; }
        catch (ArgumentNullException ex) { return Mix(x, ex.ParamName); }
    }

    public static int HardwareBytes(int x)
    {
        byte[] bytes = new byte[6];
        bytes[0] = 2;
        bytes[5] = (byte)x;
        var value = new PhysicalAddress(bytes);
        int h = Mix(x, value.ToString());
        bytes[1] = 161;
        byte[] snapshot = value.GetAddressBytes();
        snapshot[0] = 99;
        return Mix(h + value.GetAddressBytes()[0] * 31 + snapshot[1], value.ToString());
    }

    public static int HardwareParse(int x)
    {
        string input = x < 0 ? "02:00:00:aa:bb:cc" : "0200.00Aa.bBCc";
        var first = PhysicalAddress.Parse(input);
        var second = PhysicalAddress.Parse("02-00-00-AA-BB-CC");
        int h = Mix(x, first.ToString());
        h += first.Equals(second) && first.GetHashCode() == second.GetHashCode() ? 17 : 0;
        return Mix(h + second.GetAddressBytes().Length, second.ToString());
    }

    public static int HardwareChars(int x)
    {
        string input = x < 0 ? "#0200:00AB:CDEF" : "#AA-bb";
        var address = PhysicalAddress.Parse(input.AsSpan(1));
        int h = Mix(x, address.ToString());
        if (PhysicalAddress.TryParse(input.AsSpan(x < 0 ? 0 : 1), out var other)) return Mix(h, other.ToString());
        return h + (other == null ? 7 : 0);
    }

    public static int HardwareNone(int x)
    {
        string input = x < 0 ? null : "";
        var value = PhysicalAddress.Parse(input);
        int h = value == PhysicalAddress.None ? 1 : 0;
        h += value.Equals(PhysicalAddress.None) ? 17 : 0;
        if (PhysicalAddress.TryParse(input, out var parsed))
            h = Mix(h + parsed.GetAddressBytes().Length, parsed.ToString());
        return Mix(h, PhysicalAddress.None.ToString());
    }

    public static int HardwareFailure(int x)
    {
        string input = x < 0 ? "ab:cd" : x == 0 ? "ab:cd-ef:01:23:45" : "g1";
        if (PhysicalAddress.TryParse(input, out var value) || value != null) return 1;
        try { return Mix(x, PhysicalAddress.Parse(input).ToString()); }
        catch (FormatException) { return x ^ 121; }
    }

    public static int HardwareHash(int x)
    {
        byte[] bytes = new byte[2];
        bytes[1] = (byte)x;
        var a = new PhysicalAddress(bytes);
        int first = a.GetHashCode();
        bytes[0] = 19;
        var b = new PhysicalAddress(bytes);
        int h = first == a.GetHashCode() ? 1 : 0;
        return Mix(h + (a.Equals(b) ? 17 : 0), a.ToString());
    }

    public static int HardwareNullEquals(int x)
    {
        var address = new PhysicalAddress(null);
        var other = x < 0 ? address : PhysicalAddress.None;
        try { return address.Equals(other) ? 1 : 0; }
        catch (NullReferenceException) { return x ^ 419; }
    }

    public static int HardwareNull(int x)
    {
        var address = new PhysicalAddress(null);
        int h = Mix(x, address.ToString());
        try { return address.GetAddressBytes().Length; }
        catch (NullReferenceException) { return h ^ 119; }
    }

    public static int InvalidDomain(int x)
    {
        try { return Mix(x, new UnixDomainSocketEndPoint(x < 0 ? "" : null).ToString()); }
        catch (ArgumentOutOfRangeException ex) { return Mix(x + 17, ex.ParamName); }
        catch (ArgumentNullException ex) { return Mix(x, ex.ParamName); }
    }
}
