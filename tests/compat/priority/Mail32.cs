using System;
using System.IO;
using System.Net.Mail;
using System.Net.Mime;
using System.Text;

public static class Mail32Cases
{
    public static int Addresses(int x)
    {
        var a = new MailAddress(" \"Jane Doe\" <jane@example.invalid> ");
        var b = new MailAddress("bob@sample.invalid", "Bob");
        var c = new MailAddress("label <alice@test.invalid>", "A", Encoding.UTF8);
        return a.User.Length + a.Host.Length + a.DisplayName.Length + b.Address.Length +
               b.DisplayName.Length + c.DisplayName.Length + c.User.Length + (x & 3);
    }

    public static int InvalidAddresses(int x)
    {
        int n = 0;
        try { new MailAddress("foo..bar@test.invalid"); }
        catch (FormatException) { n++; }
        try { new MailAddress(""); }
        catch (ArgumentException) { n += 2; }
        try { new MailAddress(null!); }
        catch (ArgumentNullException) { n += 4; }
        return n + (x & 1);
    }

    public static int Messages(int x)
    {
        var list = new MailAddressCollection();
        list.Add("a@local, \"Family, Given\" <b@local>");
        var a = new MailMessage("from@local", "to@local, f@local", "label", "é");
        var b = new MailMessage(a.From!, new MailAddress("d@local"));
        var c = new MailMessage("c@local", "d@local");
        a.To.Add("e@local");
        b.Bcc.Add("blind@local");
        c.CC.Add("copy@local");
        b.Sender = a.From;
        c.From = b.Sender;
        b.ReplyToList.Add("reply@local");
        int n = (a.To == a.To ? 7 : 0) + c.From!.Address.Length + b.Sender!.User.Length +
                a.BodyEncoding!.CodePage + a.Subject.Length + a.Body.Length + (x & 7);
        a.Dispose();
        return n;
    }

    public static int Subjects(int x)
    {
        var msg = new MailMessage();
        msg.Subject = "été";
        msg.Body = "body";
        int n = msg.SubjectEncoding!.CodePage + msg.BodyEncoding!.CodePage;
        msg.HeadersEncoding = Encoding.Unicode;
        msg.BodyEncoding = Encoding.UTF8;
        msg.SubjectEncoding = Encoding.ASCII;
        try { msg.Subject = "bad\nsubject"; }
        catch (ArgumentException) { n += 5; }
        return n + msg.HeadersEncoding.CodePage + msg.SubjectEncoding.CodePage +
               msg.BodyEncoding.CodePage + msg.Subject.Length + (x & 1);
    }

    public static int MimeParts(int x)
    {
        var type = new ContentType("text/plain; charset=utf-8; name=\"a b\"; boundary=xyz");
        var disp = new ContentDisposition("inline; filename=readme; size=123");
        int n = type.MediaType.Length + type.Name!.Length + type.CharSet!.Length + type.Boundary!.Length +
                (disp.Inline ? 5 : 0) + disp.FileName!.Length + (int)disp.Size;
        type.MediaType = "text/html";
        type.Name = "b";
        return n + type.MediaType.Length + type.Name.Length + new ContentType().MediaType.Length + (x & 1);
    }

    public static int AttachmentStrings(int x)
    {
        var a = Attachment.CreateAttachmentFromString("hello", "note");
        var type = new ContentType("text/plain; charset=utf-8; name=readme");
        var b = Attachment.CreateAttachmentFromString("é", type);
        var c = Attachment.CreateAttachmentFromString("abc", "test", Encoding.Unicode, "text/plain");
        int n = a.Name!.Length + (int)a.TransferEncoding + (int)b.TransferEncoding +
                (int)c.ContentStream.Length + (int)b.ContentStream.Length + b.Name!.Length;
        a.Name = "sample";
        a.NameEncoding = Encoding.ASCII;
        a.ContentId = "item";
        c.ContentType = type;
        c.TransferEncoding = TransferEncoding.SevenBit;
        n += a.NameEncoding.CodePage + a.ContentType.Name!.Length + a.ContentId.Length +
             a.ContentDisposition!.DispositionType.Length + (int)c.TransferEncoding +
             (c.ContentType == type ? 4 : 0);
        a.Dispose();
        return n + (x & 1);
    }

    public static int StreamAttachments(int x)
    {
        var stream = new MemoryStream();
        stream.WriteByte((byte)x);
        var type = new ContentType("text/xml; name=doc");
        var a = new Attachment(stream, "test");
        var b = new Attachment(new MemoryStream(), type);
        var c = new Attachment(new MemoryStream(), "doc", "text/plain");
        return a.ContentType.MediaType.Length + b.Name!.Length + c.Name!.Length +
               (a.ContentStream == stream ? 2 : 0) + (int)a.ContentStream.Length;
    }

    public static int AlternateViews(int x)
    {
        var a = AlternateView.CreateAlternateViewFromString("é");
        var b = AlternateView.CreateAlternateViewFromString("hello", new ContentType("text/plain"));
        var c = AlternateView.CreateAlternateViewFromString("hello", Encoding.ASCII, "text/plain");
        var d = new AlternateView(new MemoryStream());
        var e = new AlternateView(new MemoryStream(), "text/html");
        var f = new AlternateView(new MemoryStream(), new ContentType("text/xml"));
        a.BaseUri = new Uri("https://example.invalid/test");
        return (int)a.ContentStream.Length + b.ContentType.MediaType.Length + c.ContentType.CharSet!.Length +
               d.ContentType.MediaType.Length + e.ContentType.MediaType.Length + f.ContentType.MediaType.Length +
               a.BaseUri.Host.Length + (x & 3);
    }

    public static int Resources(int x)
    {
        var a = LinkedResource.CreateLinkedResourceFromString("data");
        var b = LinkedResource.CreateLinkedResourceFromString("abc", new ContentType("text/plain"));
        var c = LinkedResource.CreateLinkedResourceFromString("abcd", Encoding.UTF8, "text/html");
        var d = new LinkedResource(new MemoryStream());
        var e = new LinkedResource(new MemoryStream(), "text/plain");
        var f = new LinkedResource(new MemoryStream(), new ContentType("text/xml"));
        a.ContentLink = new Uri("https://example.invalid/item");
        return (int)a.ContentStream.Length + b.ContentType.MediaType.Length + c.ContentType.CharSet!.Length +
               d.ContentType.MediaType.Length + e.ContentType.MediaType.Length + f.ContentType.MediaType.Length +
               a.ContentLink.Host.Length + (x & 1);
    }

    public static int RecipientLists(int x)
    {
        var msg = new MailMessage("from@local", "a@local, b@local");
        var to = msg.To;
        to.Add(new MailAddress("recipient@local"));
        int n = to.Count + msg.To[2].User.Length;
        to[0] = to[2];
        to.RemoveAt(1);
        msg.ReplyToList.Add(to[0]);
        n += msg.To.Count + msg.ReplyToList[0].User.Length;
        to.Clear();
        return n + msg.To.Count + (x & 1);
    }

    public static int Parts(int x)
    {
        var msg = new MailMessage();
        var part = Attachment.CreateAttachmentFromString("hello", "note");
        var stream = part.ContentStream;
        var view = AlternateView.CreateAlternateViewFromString("view");
        var entry = LinkedResource.CreateLinkedResourceFromString("resource");
        var resource = entry.ContentStream;
        view.LinkedResources.Add(entry);
        msg.Attachments.Add(part);
        msg.AlternateViews.Add(view);
        int n = msg.Attachments[0].Name!.Length + msg.AlternateViews[0].LinkedResources.Count;
        msg.Dispose();
        return n + (stream.CanRead ? 16 : 0) + (resource.CanRead ? 8 : 0) + (x & 3);
    }

    public static int MailFailures(int x)
    {
        int n = 0;
        try { new MailMessage("", "target@local"); }
        catch (ArgumentException) { n++; }
        try { new MailAddressCollection().Add(""); }
        catch (ArgumentException) { n += 2; }
        try { new MailAddressCollection().Add("user@local,"); }
        catch (FormatException) { n += 4; }
        try { new ContentType("nonsense"); }
        catch (FormatException) { n += 8; }
        try { new Attachment((Stream)null!, "item"); }
        catch (ArgumentNullException) { n += 16; }
        try { Attachment.CreateAttachmentFromString(null!, "item"); }
        catch (ArgumentNullException) { n += 32; }
        return n + (x & 1);
    }

    public static int Identifiers(int x)
    {
        var part = Attachment.CreateAttachmentFromString("payload", "doc");
        int n = part.ContentId.Length + (part.ContentId == part.ContentId ? 64 : 0);
        try { part.ContentId = "<x>"; }
        catch (ArgumentException) { n += 2; }
        part.ContentId = "part001";
        return n + part.ContentId.Length + (x & 1);
    }

}
