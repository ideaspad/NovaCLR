using System;
using System.Net.Mail;
using System.Net.Mime;
using System.Net.Sockets;

public static class Network31Cases
{
    private static int Hash(int n, string value)
    {
        if (value == null) return n ^ 17;
        for (int i = 0; i < value.Length; ++i)
            n = unchecked(n * 31 + value[i]);
        return n ^ 23;
    }

    public static int SocketSettings(int x)
    {
        var first = new SocketAsyncEventArgs();
        var second = new SocketAsyncEventArgs((x & 1) != 0);
        var alias = second;
        int initial = first.BytesTransferred + second.Count + second.Offset;
        alias.SendPacketsSendSize = x;
        alias.DisconnectReuseSocket = x <= 0;
        return unchecked(initial + second.SendPacketsSendSize * 31 + first.SendPacketsSendSize
            + (first.DisconnectReuseSocket ? 17 : 0) + (second.DisconnectReuseSocket ? 23 : 0));
    }

    public static int MimeParameters(int x)
    {
        var content = new ContentType();
        var alias = content;
        int h = Hash(Hash(x, content.Boundary), content.CharSet);
        alias.Boundary = x < 0 ? "first part" : "A-B";
        alias.CharSet = "UTF-8";
        h = Hash(Hash(h, content.Boundary), content.CharSet);
        content.Boundary = x == 0 ? null : "";
        content.CharSet = x < 0 ? "" : null;
        return Hash(Hash(h, alias.Boundary), alias.CharSet);
    }

    public static int MimeDisposition(int x)
    {
        var d = new ContentDisposition();
        int h = Hash(x, d.DispositionType) + (d.Inline ? 1 : 0);
        d.DispositionType = x < 0 ? "Inline" : "inline";
        h = Hash(h, d.DispositionType) + (d.Inline ? 2 : 0);
        d.Inline = x != 0;
        h = Hash(h, d.DispositionType);
        d.Inline = !d.Inline;
        return Hash(h, d.DispositionType);
    }

    public static int MimeSize(int x)
    {
        var d = new ContentDisposition();
        var alias = d;
        int h = Hash(unchecked((int)d.Size), d.FileName);
        alias.Size = ((long)x << 32) | (uint)~x;
        alias.FileName = x == 0 ? "" : "file name.txt";
        h = Hash(h, d.FileName);
        h = unchecked(h * 31 + (int)(d.Size >> 32) + (int)d.Size * 7);
        d.FileName = null;
        return Hash(h, alias.FileName);
    }

    public static int MimeInvalid(int x)
    {
        var d = new ContentDisposition();
        d.DispositionType = "custom";
        try { d.DispositionType = x == 0 ? null : ""; }
        catch (ArgumentNullException e) { return Hash(Hash(x, e.ParamName), d.DispositionType); }
        catch (ArgumentException e) { return Hash(Hash(~x, e.ParamName), d.DispositionType); }
        return 0;
    }

    public static int Draft(int x)
    {
        var message = new MailMessage();
        var alias = message;
        int h = Hash(x, message.Body) + (message.IsBodyHtml ? 1 : 0);
        alias.Body = x > 0 ? "<p>local</p>" : "hello\nworld";
        alias.IsBodyHtml = x > 0;
        h = Hash(h, message.Body) + (message.IsBodyHtml ? 2 : 0);
        message.Body = null;
        return Hash(h, alias.Body);
    }
}
