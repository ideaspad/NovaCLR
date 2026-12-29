using System;
using System.IO;
using System.Xml;
using System.Xml.Linq;

public static class XmlReader32Cases
{
    private static int Digest(string text)
    {
        if (text == null) return -1;
        int result = 43;
        for (int i = 0; i < text.Length; i++) result = unchecked(result * 31 + text[i]);
        return result;
    }

    public static int Stream(int x)
    {
        var input = new StringReader(x > 0 ? "<a> <b/>c</a>" : "<a><!--old--><![CDATA[abc]]><?next ok?></a>");
        var r = XmlReader.Create(input);
        if (r.ReadState != ReadState.Initial || r.EOF || r.NodeType != XmlNodeType.None) return -1;
        int h = x;
        while (r.Read())
        {
            h = unchecked(31 * h + (int)r.NodeType + r.Depth + (r.IsEmptyElement ? 5 : 0));
            h ^= Digest(r.Name) ^ Digest(r.Value);
            if (r.HasValue) h ^= 11;
        }
        if (r.ReadState != ReadState.EndOfFile || !r.EOF || r.Read()) return -2;
        r.Close();
        if (r.ReadState != ReadState.Closed || r.EOF || r.Read()) return -3;
        return h;
    }

    public static int Settings(int x)
    {
        var input = new StringReader("<r> <!--x--><?pi data?><a/></r>");
        var settings = new XmlReaderSettings();
        settings.IgnoreWhitespace = x > 0;
        settings.IgnoreComments = x < 0;
        settings.IgnoreProcessingInstructions = x != 0;
        settings.CloseInput = true;
        settings.NameTable = new NameTable();
        var r = XmlReader.Create(input, settings);
        settings.Reset();
        int h = r.Settings.CloseInput ? 7 : 0;
        try { r.Settings.IgnoreComments = true; }
        catch (XmlException) { h ^= 53; }
        while (r.Read()) h = unchecked(h * 11 + (int)r.NodeType);
        if (r.NameTable.Get("r") != "r") return -1;
        r.Close();
        try { input.Read(); }
        catch (ObjectDisposedException) { h ^= 23; }
        return h ^ x;
    }

    public static int Attributes(int x)
    {
        var r = XmlReader.Create(new StringReader("<a x='abc' y=\"xy\"/>"));
        if (r.MoveToContent() != XmlNodeType.Element || !r.HasAttributes || r.AttributeCount != 2) return -1;
        int h = Digest(r.GetAttribute(0)) ^ Digest(r.GetAttribute("y")) ^ Digest(r.GetAttribute("x", ""));
        h ^= Digest(r[1]) ^ Digest(r["x"]) ^ Digest(r["y", ""]);
        r.MoveToAttribute(1);
        h ^= r.Depth + r.QuoteChar + Digest(r.Name);
        if (!r.MoveToFirstAttribute() || !r.ReadAttributeValue()) return -2;
        h ^= r.Depth + (int)r.NodeType + Digest(r.Value);
        if (r.ReadAttributeValue() || !r.MoveToNextAttribute() || r.MoveToNextAttribute()) return -3;
        if (!r.MoveToElement() || !r.MoveToAttribute("x") || !r.MoveToAttribute("y", "")) return -4;
        try { r.MoveToAttribute(2); }
        catch (ArgumentOutOfRangeException) { h ^= 91; }
        if (r.Read()) return -5;
        return h ^ x;
    }

    public static int Scope(int x)
    {
        var r = XmlReader.Create(new StringReader("<r xmlns:p='urn:p' xml:lang='en' xml:space='preserve'><p:v/></r>"));
        r.ReadStartElement("r");
        if (!r.IsStartElement("v", "urn:p") || !r.IsStartElement("p:v") || !r.IsStartElement()) return -1;
        int h = Digest(r.LocalName) ^ Digest(r.Prefix) ^ Digest(r.NamespaceURI) ^
            Digest(r.LookupNamespace("p")) ^ Digest(r.XmlLang) ^ (int)r.XmlSpace;
        h ^= Digest(r.BaseURI) ^ (r.IsDefault ? 13 : 7);
        r.ReadStartElement("v", "urn:p");
        r.ReadEndElement();
        return r.EOF ? h ^ x : -2;
    }

    public static int Search(int x)
    {
        var r = XmlReader.Create(new StringReader("<r><a><skip/></a><b>one</b><b>two</b></r>"));
        if (!r.ReadToFollowing("r") || !r.ReadToDescendant("a", "")) return -1;
        r.Skip();
        if (!r.IsStartElement("b")) return -2;
        int h = Digest(r.ReadElementString("b"));
        h ^= Digest(r.ReadElementContentAsString("b", ""));
        r.ReadEndElement();
        var s = XmlReader.Create(new StringReader("<r><a/><b/><b/><c/></r>"));
        if (!s.ReadToFollowing("r", "") || !s.ReadToDescendant("a") ||
            !s.ReadToNextSibling("b") || !s.ReadToNextSibling("c", "")) return -3;
        return h ^ Digest(s.Name) ^ x;
    }

    public static int Strings(int x)
    {
        var r = XmlReader.Create(new StringReader("<r><a>abc</a><b>hello<![CDATA[ there]]></b><c/></r>"));
        r.ReadStartElement();
        int h = Digest(r.ReadString());
        r.ReadEndElement();
        h ^= Digest(r.ReadElementString("b", ""));
        h ^= Digest(r.ReadElementString());
        if (r.NodeType != XmlNodeType.EndElement) return -1;
        var s = XmlReader.Create(new StringReader("<a k='123'>before<!--skip-->after</a>"));
        s.Read();
        s.MoveToFirstAttribute();
        h ^= Digest(s.ReadContentAsString());
        s.MoveToElement();
        h ^= Digest(s.ReadElementContentAsString());
        return x ^ h;
    }

    public static int Fragments(int x)
    {
        var r = XmlReader.Create(new StringReader("<r><a x='ab'><b/>a&amp;b</a><c><inner/></c></r>"));
        r.ReadStartElement();
        int h = Digest(r.ReadOuterXml());
        h ^= Digest(r.ReadInnerXml());
        if (r.NodeType != XmlNodeType.EndElement) return -1;
        return x ^ h;
    }

    public static int NodeReader(int x)
    {
        var e = XElement.Parse("<r> <a/> </r>", LoadOptions.PreserveWhitespace);
        var r = e.CreateReader();
        var other = e.CreateReader(ReaderOptions.OmitDuplicateNamespaces);
        int h = 7;
        while (r.Read())
        {
            if (!other.Read() || r.NodeType != other.NodeType) return -1;
            h = unchecked(h * 11 + (int)r.NodeType + Digest(r.Value));
        }
        if (r.CanReadBinaryContent || r.CanReadValueChunk || r.CanResolveEntity || other.Read()) return -2;
        return x ^ h;
    }

    public static int TextReader(int x)
    {
        var table = new NameTable();
        var t = new XmlTextReader(new StringReader("<r> <a/> </r>"), table);
        t.WhitespaceHandling = x > 0 ? WhitespaceHandling.None : WhitespaceHandling.All;
        t.DtdProcessing = DtdProcessing.Prohibit;
        t.Normalization = x == 0;
        int h = (int)t.WhitespaceHandling + 7 * (int)t.DtdProcessing +
            (t.Normalization ? 11 : 13) + (t.Namespaces ? 17 : 19);
        while (t.Read()) h = unchecked(h * 31 + (int)t.NodeType);
        t.Close();
        return h ^ Digest(table.Get("r"));
    }

    public static int Numeric(int x)
    {
        var r = XmlReader.Create(new StringReader("<r><a>42</a><b>2147483651</b><c>true</c><d>2.5</d><e>3.5</e><f>1.25</f></r>"));
        r.ReadStartElement();
        int sum = r.ReadElementContentAsInt();
        sum += (int)r.ReadElementContentAsLong("b", "");
        if (r.ReadElementContentAsBoolean()) sum += 11;
        sum += (int)(r.ReadElementContentAsDouble("d", "") * 10);
        sum += (int)(r.ReadElementContentAsFloat() * 10);
        sum += (int)(r.ReadElementContentAsDecimal("f", "") * 100);
        return sum ^ x;
    }

    public static int NumericAttributes(int x)
    {
        var r = XmlReader.Create(new StringReader("<r n='3' b='1' f='2.5'/>"));
        r.Read();
        r.MoveToFirstAttribute();
        int sum = r.ReadContentAsInt() + (int)r.ReadContentAsLong();
        r.MoveToNextAttribute();
        if (r.ReadContentAsBoolean()) sum += 7;
        r.MoveToNextAttribute();
        sum += (int)((r.ReadContentAsFloat() + r.ReadContentAsDouble()) * 3);
        sum += (int)(r.ReadContentAsDecimal() * 10);
        return sum ^ x;
    }

    public static int Invalid(int x)
    {
        int state = 0;
        try { _ = XmlReader.Create((System.IO.TextReader)null); }
        catch (ArgumentNullException) { state |= 1; }
        var r = XmlReader.Create(new StringReader("<!DOCTYPE r><r/>"));
        try { r.Read(); }
        catch (XmlException) { state |= 2; }
        if (r.ReadState != ReadState.Error) return -1;
        var t = XmlReader.Create(new StringReader("<r/>"));
        try { t.ReadStartElement("bad"); }
        catch (XmlException) { state |= 4; }
        try { t.ReadContentAsString(); }
        catch (InvalidOperationException) { state |= 8; }
        return state ^ x;
    }

    public static int Chunk(int x)
    {
        var r = XmlReader.Create(new StringReader("<a id='abc'>sample</a>"));
        var chars = new char[4];
        chars[0] = '#';
        chars[3] = '@';
        if (!r.CanReadValueChunk || !r.Read() || !r.MoveToFirstAttribute()) return -1;
        int h = x, n;
        while ((n = r.ReadValueChunk(chars, 1, 2)) != 0)
            h = unchecked(h * 31 + n + chars[1] + r.Value.Length);
        if (!r.Read()) return -2;
        while ((n = r.ReadValueChunk(chars, 1, 2)) != 0)
            h = unchecked(h * 31 + n + chars[2] + r.Value.Length);
        if (chars[0] != '#' || chars[3] != '@') return -3;
        return h;
    }

    public static int Binary(int x)
    {
        var r = XmlReader.Create(new StringReader("<r><a>QUJDRA==</a><b>41 4243</b><c>YQ==</c><d>4A</d></r>"));
        var bytes = new byte[4];
        bytes[0] = 51;
        bytes[3] = 59;
        r.ReadStartElement();
        if (!r.CanReadBinaryContent || !r.CanResolveEntity) return -1;
        int h = x, n;
        while ((n = r.ReadElementContentAsBase64(bytes, 1, 2)) != 0)
            h = unchecked(h * 31 + bytes[1] + n * bytes[2] + (int)r.NodeType);
        while ((n = r.ReadElementContentAsBinHex(bytes, 1, 2)) != 0)
            h = unchecked(h * 31 + bytes[1] + n * bytes[2] + (int)r.NodeType);
        r.ReadStartElement("c");
        while ((n = r.ReadContentAsBase64(bytes, 1, 2)) != 0) h ^= n + bytes[1];
        r.ReadEndElement();
        r.ReadStartElement("d");
        while ((n = r.ReadContentAsBinHex(bytes, 1, 2)) != 0) h ^= n + bytes[1];
        r.ReadEndElement();
        r.ReadEndElement();
        if (!r.EOF || bytes[0] != 51 || bytes[3] != 59) return -2;
        return h;
    }

    public static int ConversionFailure(int x)
    {
        int state = 0;
        var r = XmlReader.Create(new StringReader("<r><a>1.5</a><b/><c>2</c></r>"));
        r.ReadStartElement();
        try { _ = r.ReadElementContentAsInt("a", ""); }
        catch (XmlException) { state |= 1; }
        if (r.NodeType != XmlNodeType.EndElement || r.Name != "a") return -1;
        r.ReadEndElement();
        try { _ = r.ReadElementContentAsInt(); }
        catch (FormatException) { state |= 2; }
        return x ^ state ^ r.ReadElementContentAsInt();
    }

    public static int ContentConversions(int x)
    {
        var r = XmlReader.Create(new StringReader("<r><i>7</i><l>35</l><d>0.25</d><f>0.5</f><b>0</b><m>1.5</m></r>"));
        r.ReadStartElement();
        int h = r.ReadElementContentAsInt("i", "") + (int)r.ReadElementContentAsLong();
        h += (int)(r.ReadElementContentAsDouble() * 100);
        h += (int)(r.ReadElementContentAsFloat("f", "") * 100);
        if (r.ReadElementContentAsBoolean("b", "")) return -1;
        return x ^ h ^ (int)(r.ReadElementContentAsDecimal() * 10);
    }

    public static int Lifetime(int x)
    {
        var source = new StringReader("<r><a/></r>");
        var settings = new XmlReaderSettings { CloseInput = true };
        int result = 0;
        try
        {
            using var r = XmlReader.Create(source, settings);
            r.ReadStartElement();
            result = Digest(r.Name);
            if (x < 0) throw new InvalidOperationException();
        }
        catch (InvalidOperationException) { result ^= 11; }
        try { _ = source.Peek(); }
        catch (ObjectDisposedException) { result ^= 17; }
        var other = XmlReader.Create(new StringReader("<a/>"));
        other.Dispose();
        if (other.ReadState != ReadState.Closed) return -1;
        return result ^ x;
    }

    public static int Subtree(int x)
    {
        var r = XmlReader.Create(new StringReader("<r><a><child>hi</child></a><b/></r>"));
        r.ReadStartElement();
        var sub = r.ReadSubtree();
        int h = 0;
        if (x >= 0)
        {
            while (sub.Read())
                h = unchecked(h * 19 + (int)sub.NodeType + sub.Depth + r.Depth);
            if (!sub.EOF) return -1;
        }
        sub.Close();
        if (r.NodeType != XmlNodeType.EndElement || r.Name != "a" || r.Depth != 1) return -2;
        r.ReadEndElement();
        var empty = r.ReadSubtree();
        if (!empty.Read() || !empty.IsEmptyElement || empty.Read()) return -3;
        empty.Close();
        if (!r.IsEmptyElement || r.Name != "b") return -4;
        return x ^ h;
    }

    public static int Declaration(int x)
    {
        string input = "<?xml version='1.0' encoding='utf-8' standalone='yes'?><root/>";
        var r = XmlReader.Create(new StringReader(input));
        if (!r.Read() || r.NodeType != XmlNodeType.XmlDeclaration || r.Name != "xml") return -1;
        int h = Digest(r.Value) ^ r.AttributeCount ^ Digest(r.GetAttribute("encoding"));
        if (!r.MoveToAttribute("standalone") || r.Value != "yes" || !r.Read() || r.Name != "root") return -2;
        var doc = XDocument.Parse(input);
        var old = doc.Declaration;
        var copy = new XDeclaration(old);
        old.Encoding = "other";
        old.Standalone = x < 0 ? "no" : null;
        old.Version = "1.1";
        doc.Declaration = new XDeclaration(copy.Version, copy.Encoding, copy.Standalone);
        if (doc.Declaration.Version != "1.0" || doc.Declaration.Encoding != "utf-8" ||
            doc.Declaration.Standalone != "yes") return -3;
        return x ^ h ^ Digest(old.Standalone) ^ Digest(old.Version);
    }

    public static int TextOptions(int x)
    {
        var table = new NameTable();
        var a = new XmlTextReader(new StringReader("<r/>"));
        var b = new XmlTextReader("urn:test", new StringReader("<r/>"));
        var c = new XmlTextReader("urn:test", new StringReader("<r/>"), table);
        var d = XmlReader.Create(new StringReader("<r/>"), new XmlReaderSettings(), "urn:test");
        a.Namespaces = true;
        c.EntityHandling = EntityHandling.ExpandEntities;
        int h = (int)c.EntityHandling ^ (int)a.EntityHandling;
        if (!c.Read() || b.BaseURI != d.BaseURI || c.BaseURI != d.BaseURI || table.Get("r") != "r")
            return -1;
        try { c.ResolveEntity(); }
        catch (InvalidOperationException) { h ^= 73; }
        return x ^ h ^ Digest(d.BaseURI);
    }
}
