using System;
using System.Net;
using System.Net.Mail;
using System.Net.Mime;
using System.Net.NetworkInformation;
using System.Net.Sockets;
using System.Net.WebSockets;

public static class Network32Cases
{
    private static int Mix(int seed, string s)
    {
        if (s == null) return seed ^ 139;
        for (int i = 0; i < s.Length; i++) seed = unchecked(seed * 31 + s[i]);
        return seed ^ 41;
    }

    public static int PacketBytes(int x)
    {
        byte[] bytes = new byte[8];
        int index = x & 3;
        var full = new SendPacketsElement(bytes);
        var part = new SendPacketsElement(bytes, index, 5);
        var tail = new SendPacketsElement(bytes, 8, 0, x < 0);
        part.Buffer[index] = (byte)x;
        int h = full.Count + full.Buffer[index] * 17 + part.Offset * 7 + part.Count;
        h = unchecked(h * 31 + (int)tail.OffsetLong + tail.Count + (tail.EndOfPacket ? 1 : 0));
        return Mix(h, part.FilePath);
    }

    public static int PacketPaths(int x)
    {
        string name = x < 0 ? "one" : "";
        var full = new SendPacketsElement(name);
        var part = new SendPacketsElement(name, x & 15, 5);
        var last = new SendPacketsElement(name, int.MaxValue, 4, x != 0);
        int h = Mix(full.Count + full.Offset, full.FilePath);
        h = Mix(unchecked(h * 31 + part.Count + part.Offset), part.FilePath);
        return unchecked(h + (last.EndOfPacket ? 3 : 0) + last.Offset +
                         last.Count + (full.Buffer == null ? 1 : 0));
    }

    public static int PacketLarge(int x)
    {
        long offset = (1L << 35) + x;
        var first = new SendPacketsElement("p", offset, 3);
        var second = new SendPacketsElement("q", offset + 1, 7, x > 0);
        int h = unchecked((int)first.OffsetLong + (int)(second.OffsetLong >> 32) * 17 + second.Count);
        try { return first.Offset; }
        catch (OverflowException) { return h + (second.EndOfPacket ? 5 : 0); }
    }

    public static int PacketMemory(int x)
    {
        var bytes = new byte[6];
        var memory = new ReadOnlyMemory<byte>(bytes, x & 1, (x & 3) + 1);
        var a = new SendPacketsElement(memory);
        var b = new SendPacketsElement(memory, x < 0);
        return a.Count * 31 + b.Count * 7 + a.Offset + (a.Buffer == null ? 4 : 0) +
               (b.EndOfPacket ? 2 : 0) + (b.FilePath == null ? 1 : 0);
    }

    public static int PacketInvalid(int x)
    {
        try
        {
            if (x < 0) return new SendPacketsElement((string)null, -1, -1).Count;
            if (x == 0) return new SendPacketsElement((byte[])null).Count;
            return new SendPacketsElement(new byte[3], x, int.MaxValue).Count;
        }
        catch (ArgumentNullException e) { return Mix(x, e.ParamName); }
        catch (ArgumentOutOfRangeException e) { return Mix(~x, e.ParamName); }
    }

    public static int PacketInvalidPathRange(int x)
    {
        try { return new SendPacketsElement("p", (long)x, -1, true).Offset; }
        catch (ArgumentOutOfRangeException e) { return Mix(x, e.ParamName); }
    }

    public static int EventBuffers(int x)
    {
        var e = new SocketAsyncEventArgs();
        var alias = e;
        var bytes = new byte[8];
        e.SetBuffer(-1, -2);
        int h = e.Offset + e.Count + (e.Buffer == null ? 3 : 0);
        alias.SetBuffer(bytes, x & 3, 2);
        e.Buffer[1] = (byte)x;
        h = h * 31 + bytes[1] + alias.Offset * 13 + alias.Count;
        e.SetBuffer(8, 0);
        h = h * 17 + e.Offset + e.Count;
        e.SetBuffer(null, -2, 64);
        return h + (alias.Buffer == null ? 37 : 0) + alias.Offset + alias.Count;
    }

    public static int EventRetain(int x)
    {
        var e = new SocketAsyncEventArgs();
        var b = new byte[5];
        e.SetBuffer(b, 1, 3);
        try { e.SetBuffer(new byte[2], x, 3); }
        catch (ArgumentOutOfRangeException ex)
        {
            return Mix(e.Count + e.Offset * 7 + e.Buffer.Length * 13, ex.ParamName);
        }
        return 0;
    }

    public static int EventMemory(int x)
    {
        var e = new SocketAsyncEventArgs();
        var b = new byte[7];
        e.SetBuffer(b, 2, 1);
        int h = e.MemoryBuffer.Length;
        e.SetBuffer(new Memory<byte>(b, 2, 4));
        var view = e.MemoryBuffer;
        view.Span[0] = (byte)x;
        h = h * 31 + e.Offset + e.Count * 13 + b[2] + (e.Buffer == null ? 1 : 0);
        try { e.SetBuffer(0, 1); }
        catch (InvalidOperationException) { return h + view.Length; }
        return 0;
    }

    public static int EventFlags(int x)
    {
        var e = new SocketAsyncEventArgs();
        int h = (int)e.LastOperation + (int)e.SendPacketsFlags + (int)e.SocketFlags + (int)e.SocketError;
        e.SendPacketsFlags = (TransmitFileOptions)x;
        e.SocketFlags = (SocketFlags)~x;
        e.SocketError = (SocketError)(x >> 1);
        return unchecked(h + (int)e.SendPacketsFlags * 7 + (int)e.SocketFlags * 3 + (int)e.SocketError);
    }

    public static int AddressCapacity(int x)
    {
        var a = new SocketAddress(x < 0 ? AddressFamily.InterNetworkV6 : AddressFamily.InterNetwork);
        var b = new SocketAddress(AddressFamily.Unix);
        return a.Size + ((int)a.Family * 31) + b.Size * 3 + a[0] + b[1] +
               SocketAddress.GetMaximumAddressSize((AddressFamily)x);
    }

    public static int AddressBytes(int x)
    {
        var a = new SocketAddress(AddressFamily.InterNetwork, 8);
        a[2] = (byte)x;
        var buf = a.Buffer;
        buf.Span[7] = (byte)~x;
        a[1] = 255;
        a.Size = 3;
        int h = (int)a.Family * 3 + a[2] + a.Size + a.Buffer.Length;
        a.Size = 8;
        return h + a[7] + buf.Span[2];
    }

    public static int AddressEquality(int x)
    {
        var a = new SocketAddress(AddressFamily.InterNetwork, 6);
        var b = new SocketAddress(AddressFamily.InterNetwork, 6);
        var c = new SocketAddress(AddressFamily.InterNetwork, 7);
        a.Size = 2;
        c.Size = 2;
        int h = (a.Equals(b) ? 1 : 0) + (a.Equals(c) ? 2 : 0);
        b[5] = (byte)x;
        return h + (a.Equals(b) ? 4 : 0) + (a.Equals((SocketAddress)null) ? 8 : 0);
    }

    public static int AddressRange(int x)
    {
        var a = new SocketAddress(AddressFamily.InterNetwork, 7);
        try
        {
            if (x < 0) return new SocketAddress(AddressFamily.InterNetwork, 1).Size;
            if (x > 0) a.Size = 8;
            a.Size = 0;
            return a[0];
        }
        catch (ArgumentOutOfRangeException e) { return Mix(a.Size, e.ParamName); }
        catch (IndexOutOfRangeException) { return a.Size + 18; }
    }

    public static int Receive(int x)
    {
        try
        {
            var r = new WebSocketReceiveResult(x, (WebSocketMessageType)(x & 3), x != 0);
            return Mix(unchecked(r.Count * 31 + (int)r.MessageType + (r.EndOfMessage ? 4 : 0)),
                       r.CloseStatusDescription);
        }
        catch (ArgumentOutOfRangeException e) { return Mix(x, e.ParamName); }
    }

    public static int MailOptions(int x)
    {
        var m = new MailMessage();
        int h = (int)m.Priority + (int)m.BodyTransferEncoding * 7 + (int)m.DeliveryNotificationOptions;
        m.Priority = (MailPriority)x;
        m.BodyTransferEncoding = (TransferEncoding)(x >> 1);
        m.DeliveryNotificationOptions = x < 0 ? DeliveryNotificationOptions.Never :
            DeliveryNotificationOptions.OnSuccess | DeliveryNotificationOptions.OnFailure;
        return unchecked(h + (int)m.Priority * 17 + (int)m.BodyTransferEncoding + (int)m.DeliveryNotificationOptions);
    }

    public static int MailInvalid(int x)
    {
        var m = new MailMessage();
        m.DeliveryNotificationOptions = DeliveryNotificationOptions.Delay;
        try { m.DeliveryNotificationOptions = (DeliveryNotificationOptions)(x | 8); }
        catch (ArgumentOutOfRangeException e)
        {
            return Mix((int)m.DeliveryNotificationOptions, e.ParamName);
        }
        return -1;
    }

    public static int PhysicalSource(int x)
    {
        var source = new byte[5];
        source[2] = (byte)x;
        var address = new PhysicalAddress(source);
        source[1] = (byte)~x;
        var copy = address.GetAddressBytes();
        copy[2] = 7;
        return address.GetAddressBytes()[2] + copy[2] * 31 + copy[1] * 17;
    }

    public static int PhysicalNotation(int x)
    {
        string s = x < 0 ? "aa-bb-CC-dd" : x == 0 ? "AA:bb:CC:dd:ee:FF" : "aabb.ccdd.eeff";
        var a = PhysicalAddress.Parse(s);
        var b = PhysicalAddress.Parse((x > 0 ? "1122:3344:55aa" : "aB02").AsSpan());
        var first = a.GetAddressBytes();
        var second = b.GetAddressBytes();
        return first.Length + first[0] * 3 + second[1] * 7 + second[second.Length - 1] * 17;
    }

    public static int PhysicalFormat(int x)
    {
        string s = x < 0 ? "ab::cd" : x == 0 ? "112" : "ff.ef.0c.3e.45.67";
        try { return PhysicalAddress.Parse(s).GetAddressBytes().Length; }
        catch (FormatException)
        {
            string empty = x == 0 ? null : "";
            return PhysicalAddress.Parse(empty).GetAddressBytes().Length + 19;
        }
    }

    public static int SingletonAddress(int x)
    {
        var empty = PhysicalAddress.None;
        var parsed = PhysicalAddress.Parse((string)null);
        return x + empty.GetAddressBytes().Length + parsed.GetAddressBytes().Length * 5;
    }

    public static int CachePolicy(int x)
    {
        var a = new System.Net.Cache.RequestCachePolicy();
        try
        {
            var b = new System.Net.Cache.RequestCachePolicy((System.Net.Cache.RequestCacheLevel)x);
            var c = new System.Net.Cache.RequestCachePolicy(System.Net.Cache.RequestCacheLevel.NoCacheNoStore);
            return (int)a.Level + (int)b.Level * 17 + (int)c.Level;
        }
        catch (ArgumentOutOfRangeException ex) { return Mix((int)a.Level, ex.ParamName); }
    }

    public static int EndpointEncode(int x)
    {
        var ep = new IPEndPoint(IPAddress.Parse("192.0.2.18"), x & 65535);
        var a = ep.Serialize();
        int h = a.Size + a[2] * 31 + a[3] * 13 + a[4] * 7 + a[7];
        a[3] = 73;
        a[7] ^= 9;
        var peer = ep.Create(a);
        var pair = peer.Serialize();
        a[7] = 0;
        return unchecked(h + ep.Port + pair[3] * 31 + pair[7] * 13 + (int)peer.AddressFamily);
    }

    public static int EndpointScoped(int x)
    {
        EndPoint ep = new IPEndPoint(IPAddress.Parse(x < 0 ? "fe80::1%258" : "2001:db8::1%258"), x & 65535);
        var a = ep.Serialize();
        int h = a[24] + a[25] * 3 + a[23] * 7 + a[8] * 13 + a[2] * 31;
        var round = ep.Create(a).Serialize();
        return h * 17 + round[24] + round[25] * 31 + round[3] + round.Size;
    }

    public static int EndpointErrors(int x)
    {
        EndPoint ep = new IPEndPoint(IPAddress.IPv6Any, 12);
        try
        {
            var input = x == 0 ? null : new SocketAddress(x < 0 ? AddressFamily.InterNetwork : AddressFamily.Unix);
            return (int)ep.Create(input).AddressFamily;
        }
        catch (ArgumentNullException e) { return Mix(x, e.ParamName); }
        catch (ArgumentException e) { return Mix(~x, e.ParamName); }
    }

    public static int EndpointBacking(int x)
    {
        var ep = new IPEndPoint(IPAddress.Any, 12);
        var a = new SocketAddress(AddressFamily.InterNetworkV6, x < 0 ? 23 : x == 0 ? 26 : 28);
        a.Size = 16;
        try { return (int)ep.Create(a).AddressFamily; }
        catch (ArgumentOutOfRangeException e) { return Mix(x, e.ParamName); }
    }
}
