using System;
using System.IO;
using System.Text;
using System.Xml;
using System.Xml.Linq;

public static class XmlWrite32Cases
{
    private static int Digest(string text)
    {
        if (text == null) return -1;
        int result = 43;
        for (int i = 0; i < text.Length; i++) result = unchecked(result * 31 + text[i]);
        return result;
    }

    public static int Element(int x)
    {
        var b = new StringBuilder();
        var s = new XmlWriterSettings { OmitXmlDeclaration = true };
        var w = XmlWriter.Create(b, s);
        if (w.WriteState != WriteState.Start) return -1;
        w.WriteStartElement("root");
        if (w.WriteState != WriteState.Element) return -2;
        w.WriteStartAttribute("item");
        if (w.WriteState != WriteState.Attribute) return -3;
        w.WriteString("\"&<>\n\t");
        w.WriteEndAttribute();
        w.WriteAttributeString("id", x < 0 ? "n" : "p");
        w.WriteElementString("field", x == 0 ? "" : "<&>");
        w.WriteStartElement("child");
        w.WriteFullEndElement();
        w.WriteEndElement();
        w.Flush();
        int state = Digest(b.ToString());
        w.Close();
        if (w.WriteState != WriteState.Closed) return -4;
        return state ^ x;
    }

    public static int Settings(int x)
    {
        var b = new StringBuilder();
        var s = new XmlWriterSettings();
        s.Indent = true;
        s.IndentChars = "  ";
        s.NewLineChars = "\n";
        s.NewLineOnAttributes = x < 0;
        using (var w = XmlWriter.Create(b, s))
        {
            s.Reset();
            if (!w.Settings.Indent || w.Settings.NewLineChars != "\n") return -1;
            w.WriteStartDocument(x > 0);
            w.WriteStartElement("root");
            w.WriteAttributeString("id", "a");
            w.WriteElementString("child", "test");
            w.WriteEndDocument();
        }
        return Digest(b.ToString()) ^ x;
    }

    public static int Nodes(int x)
    {
        var sink = new StringWriter();
        var w = XmlWriter.Create(sink);
        w.WriteStartDocument();
        w.WriteProcessingInstruction("application", "hello");
        w.WriteComment("x--y-");
        w.WriteStartElement("value");
        w.WriteWhitespace(" ");
        w.WriteCData("one]]>two");
        w.WriteEntityRef("amp");
        w.WriteCharEntity('é');
        w.WriteSurrogateCharEntity('\uDE00', '\uD83D');
        w.WriteRaw(x > 0 ? "<a/>" : "<b/>");
        w.WriteEndElement();
        w.Dispose();
        return x ^ Digest(sink.ToString());
    }

    public static int Namespaces(int x)
    {
        var b = new StringBuilder();
        var w = XmlWriter.Create(b, new XmlWriterSettings { OmitXmlDeclaration = true });
        w.WriteStartElement("p", "book", "urn:books");
        if (w.LookupPrefix("urn:books") != "p") return -1;
        w.WriteAttributeString("p", "id", "urn:books", "3");
        w.WriteAttributeString("xml", "lang", "http://www.w3.org/XML/1998/namespace", "en");
        w.WriteStartAttribute("xml", "space", "http://www.w3.org/XML/1998/namespace");
        w.WriteString("preserve");
        w.WriteEndAttribute();
        if (w.XmlLang != "en" || w.XmlSpace != XmlSpace.Preserve) return -2;
        w.WriteElementString("p", "name", "urn:books", "a");
        w.WriteStartElement("section", "urn:other");
        w.WriteQualifiedName("id", "urn:books");
        w.WriteEndElement();
        w.WriteEndElement();
        w.Close();
        return x ^ Digest(b.ToString());
    }

    public static int Names(int x)
    {
        var b = new StringBuilder();
        var w = XmlWriter.Create(b);
        w.WriteStartElement("root");
        w.WriteAttributeString("name", "", "a");
        w.WriteStartAttribute("other", "");
        w.WriteName("x:book");
        w.WriteEndAttribute();
        w.WriteElementString("child", "", "text");
        w.WriteNmToken("p-q");
        w.WriteStartElement("nested");
        w.WriteName("name");
        w.Close();
        return Digest(b.ToString()) ^ x;
    }

    public static int Values(int x)
    {
        var s = new StringWriter();
        var w = XmlWriter.Create(s, new XmlWriterSettings { OmitXmlDeclaration = true });
        w.WriteStartElement("numbers");
        w.WriteValue(x < 0);
        w.WriteValue("|");
        w.WriteValue(x);
        w.WriteString("|");
        w.WriteValue(5000000000L + x);
        w.WriteString("|");
        w.WriteValue(1.25f);
        w.WriteString("|");
        w.WriteValue(3.5);
        w.WriteString("|");
        w.WriteValue(12.75m);
        w.Close();
        return Digest(s.ToString());
    }

    public static int Buffers(int x)
    {
        var s = new StringBuilder();
        XmlWriter w = XmlWriter.Create(s);
        var chars = new char[] { 'a', '<', '&', 'Q', 'R' };
        var bytes = new byte[] { 1, 2, 3, 4, 5, 6 };
        w.WriteStartElement("root");
        w.WriteChars(chars, 1, 3);
        w.WriteRaw(chars, 3, 2);
        w.WriteBinHex(bytes, 1, 3);
        w.WriteBase64(bytes, 1, 1);
        w.WriteBase64(bytes, 2, 4);
        w.WriteEndElement();
        w.Close();
        return Digest(s.ToString()) ^ x;
    }

    public static int DynamicBuffers(int x)
    {
        var s = new StringBuilder();
        XmlWriter w = XmlWriter.Create(s);
        var chars = new char[] { 'a', '<', '&', 'Q', 'R' };
        var bytes = new byte[6];
        for (int i = 0; i < bytes.Length; i++) bytes[i] = unchecked((byte)(x + i + 1));
        w.WriteStartElement("root");
        w.WriteChars(chars, 1, 3);
        w.WriteRaw(chars, 3, 2);
        w.WriteBinHex(bytes, 1, 3);
        w.WriteBase64(bytes, 1, 1);
        w.WriteBase64(bytes, 2, 4);
        w.WriteEndElement();
        w.Close();
        return Digest(s.ToString()) ^ x;
    }

    public static int Fragment(int x)
    {
        var b = new StringBuilder();
        var w = XmlWriter.Create(b, new XmlWriterSettings
        {
            ConformanceLevel = ConformanceLevel.Fragment,
            NewLineChars = "|",
            NewLineHandling = x > 0 ? NewLineHandling.Entitize : NewLineHandling.Replace
        });
        w.WriteElementString("one", "1\r\n2");
        w.WriteElementString("two", "x\ry");
        w.Close();
        return x ^ Digest(b.ToString());
    }

    public static int Incorrect(int x)
    {
        int state = 0;
        var w = XmlWriter.Create(new StringBuilder());
        try { w.WriteEndElement(); }
        catch (InvalidOperationException) { state |= 1; }
        if (w.WriteState != WriteState.Error) return -1;
        w.Close();
        var other = XmlWriter.Create(new StringBuilder());
        other.WriteStartElement("node");
        other.WriteAttributeString("id", "1");
        try { other.WriteAttributeString("id", "2"); }
        catch (XmlException) { state |= 2; }
        if (other.WriteState != WriteState.Error) return -2;
        other.Close();
        var t = XmlWriter.Create(new StringBuilder());
        try { t.WriteStartElement("bad:name"); }
        catch (ArgumentException) { state |= 4; }
        return x ^ state;
    }

    public static int Legacy(int x)
    {
        var s = new StringWriter();
        var w = new XmlTextWriter(s);
        w.Formatting = Formatting.Indented;
        w.IndentChar = ' ';
        w.Indentation = 3;
        w.QuoteChar = '\'';
        w.Namespaces = true;
        if (!w.Namespaces || w.Indentation != 3 || w.Formatting != Formatting.Indented ||
            w.IndentChar != ' ' || w.QuoteChar != '\'') return -1;
        w.WriteStartElement("legacy");
        w.WriteAttributeString("id", "x'y");
        w.WriteElementString("name", "example");
        w.Close();
        return x ^ Digest(s.ToString());
    }

    public static int CopyNodes(int x)
    {
        var b = new StringBuilder();
        var w = XmlWriter.Create(b);
        var r = XmlReader.Create(new StringReader("<r id='&lt;'><a></a><b/>tail</r>"));
        r.Read();
        w.WriteStartElement("root");
        w.WriteAttributes(r, true);
        if (r.NodeType != XmlNodeType.Element || r.Name != "r") return -1;
        w.WriteNode(r, false);
        w.WriteEndElement();
        w.Close();
        return r.EOF ? Digest(b.ToString()) ^ x : -2;
    }

    public static int TreeOutput(int x)
    {
        var b = new StringBuilder();
        var w = XmlWriter.Create(b, new XmlWriterSettings { OmitXmlDeclaration = true });
        w.WriteStartElement("v");
        XElement.Parse("<r><c a='3'/><![CDATA[test]]></r>").WriteTo(w);
        w.Close();
        int state = Digest(b.ToString());
        var sink = new StringBuilder();
        var other = XmlWriter.Create(sink);
        XElement.Parse("<r><a>hi</a></r>").Save(other);
        other.Close();
        state ^= Digest(sink.ToString());
        var target = new StringBuilder();
        var last = XmlWriter.Create(target);
        XDocument.Parse("<?xml version='1.0' standalone='yes'?><doc/>").Save(last);
        last.Close();
        return state ^ x ^ Digest(target.ToString());
    }

    public static int DocType(int x)
    {
        var b = new StringBuilder();
        var w = XmlWriter.Create(b);
        w.WriteDocType("doc", null, null, x < 0 ? "<!ELEMENT doc EMPTY>" : null);
        w.WriteStartElement("doc");
        w.WriteEndDocument();
        w.Close();
        return Digest(b.ToString()) ^ x;
    }

    public static int OutputOptions(int x)
    {
        var target = new StringWriter();
        var s = new XmlWriterSettings { OmitXmlDeclaration = true, CloseOutput = x < 0 };
        var w = XmlWriter.Create(target, s);
        int h = w.Settings.Encoding.CodePage;
        try { w.Settings.Indent = true; }
        catch (XmlException) { h ^= 13; }
        w.WriteStartElement("empty");
        w.WriteString("");
        w.Close();
        try { target.Write("!"); }
        catch (ObjectDisposedException) { h ^= 31; }
        return Digest(target.ToString()) ^ h ^ x;
    }

    public static int BufferBounds(int x)
    {
        var b = new StringBuilder();
        var w = XmlWriter.Create(b);
        var data = new byte[2];
        int state = 0;
        w.WriteStartElement("x");
        try { w.WriteBase64(data, 1, 2); }
        catch (ArgumentOutOfRangeException) { state |= 1; }
        var other = XmlWriter.Create(new StringBuilder());
        try { other.WriteWhitespace("not whitespace"); }
        catch (ArgumentException) { state |= 2; }
        return x ^ state ^ ((int)w.WriteState << 3) ^ ((int)other.WriteState << 8);
    }
}
