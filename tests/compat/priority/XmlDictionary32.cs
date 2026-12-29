using System;
using System.IO;
using System.Text;
using System.Xml;

public static class XmlDictionary32Cases
{
    static int Hash(string s)
    {
        int h = 17;
        for (int i = 0; i < s.Length; i++) h = unchecked(h * 31 + s[i]);
        return h;
    }

    public static int Wrapper(int x)
    {
        var plain = XmlReader.Create(new StringReader("<r a='v'><n>42</n></r>"));
        var r = XmlDictionaryReader.CreateDictionaryReader(plain);
        if (r == plain || XmlDictionaryReader.CreateDictionaryReader(r) != r) return -1;
        var d = new XmlDictionary();
        var root = d.Add("r");
        var n = d.Add("n");
        var empty = XmlDictionaryString.Empty;
        r.MoveToStartElement(root, empty);
        if (!r.IsStartElement(root, empty) || !r.IsLocalName(root) || !r.IsNamespaceUri(empty)) return -2;
        int h = Hash(r.GetAttribute(d.Add("a"), empty));
        r.ReadFullStartElement(root, empty);
        if (!r.IsLocalName("n") || !r.IsNamespaceUri("") || plain.Name != "n") return -3;
        r.MoveToStartElement("n", "");
        r.ReadStartElement(n, empty);
        h ^= r.ReadContentAsInt();
        r.ReadEndElement();
        r.ReadEndElement();
        if (r.CanCanonicalize) h ^= 17;
        return x ^ h ^ r.Quotas.MaxDepth ^ (plain.EOF ? 97 : 0);
    }

    public static int Boundaries(int x)
    {
        var r = XmlDictionaryReader.CreateDictionaryReader(XmlReader.Create(new StringReader("<r><e/><n>hi</n></r>")));
        r.MoveToStartElement();
        r.ReadFullStartElement("r");
        int h = 0;
        try { r.MoveToStartElement("different"); } catch (XmlException) { h |= 1; }
        try { r.ReadFullStartElement(); } catch (XmlException) { h |= 2; }
        r.Skip();
        r.MoveToStartElement("n");
        r.ReadFullStartElement("n", "");
        return h ^ x ^ Hash(r.ReadString());
    }

    public static int Write(int x)
    {
        var d = new XmlDictionary();
        var root = d.Add("r");
        var local = d.Add("value");
        var empty = XmlDictionaryString.Empty;
        var ns = d.Add("urn:v");
        var s = new StringBuilder();
        var sink = XmlWriter.Create(s, new XmlWriterSettings { OmitXmlDeclaration = true });
        var w = XmlDictionaryWriter.CreateDictionaryWriter(sink);
        if (w == sink || XmlDictionaryWriter.CreateDictionaryWriter(w) != w) return -1;
        w.WriteStartElement(root, empty);
        w.WriteAttributeString(d.Add("label"), empty, "a&b");
        w.WriteAttributeString("p", d.Add("id"), ns, "7");
        w.WriteStartAttribute(local, empty);
        w.WriteString(d.Add("x<y"));
        w.WriteEndAttribute();
        w.WriteStartElement("p", local, ns);
        w.WriteStartAttribute("p", d.Add("k"), ns);
        w.WriteValue(d.Add("v"));
        w.WriteEndAttribute();
        w.WriteQualifiedName(local, ns);
        w.WriteEndElement();
        w.WriteElementString(local, empty, "A");
        w.WriteElementString("p", local, ns, "B");
        w.WriteEndElement();
        w.Close();
        return x ^ Hash(s.ToString()) ^ (int)sink.WriteState ^ (w.CanCanonicalize ? 3 : 0);
    }

    public static int XmlAttributes(int x)
    {
        var d = new XmlDictionary();
        var s = new StringWriter();
        var w = XmlDictionaryWriter.CreateDictionaryWriter(XmlWriter.Create(s));
        w.WriteStartElement("r");
        w.WriteXmlnsAttribute("p", "urn:one");
        w.WriteXmlnsAttribute("q", d.Add("urn:two"));
        w.WriteXmlAttribute("lang", "en");
        w.WriteXmlAttribute(d.Add("space"), d.Add("preserve"));
        w.WriteElementString("v", "value");
        w.Close();
        return x ^ Hash(s.ToString());
    }

    public static int Copy(int x)
    {
        var buffer = new StringBuilder();
        var w = XmlDictionaryWriter.CreateDictionaryWriter(XmlWriter.Create(buffer));
        w.WriteStartElement("root");
        var a = XmlDictionaryReader.CreateDictionaryReader(XmlReader.Create(new StringReader("<a id='t'>text</a>")));
        w.WriteNode(a, true);
        var b = XmlReader.Create(new StringReader("<b/>"));
        w.WriteNode(b, false);
        w.WriteEndElement();
        w.Close();
        return x ^ Hash(buffer.ToString()) ^ (a.EOF && b.EOF ? 17 : 0);
    }

    public static int Numeric(int x)
    {
        var r = XmlDictionaryReader.CreateDictionaryReader(XmlReader.Create(new StringReader(
            "<r><a>1</a><b>42</b><c>2147483649</c><d>1.5</d><e>2.5</e><f>2.75</f><t>word</t></r>")));
        r.ReadStartElement();
        int h = r.ReadElementContentAsBoolean() ? 7 : 0;
        h ^= r.ReadElementContentAsInt();
        h ^= (int)r.ReadElementContentAsLong();
        h ^= (int)(r.ReadElementContentAsDouble() * 8);
        h ^= (int)(r.ReadElementContentAsFloat() * 7);
        h ^= (int)(r.ReadElementContentAsDecimal() * 4);
        return h ^ x ^ Hash(r.ReadElementContentAsString());
    }

    public static int TextInput(int x)
    {
        var bytes = Encoding.UTF8.GetBytes("<r xmlns='urn:test'><v>café &amp; 茶</v></r>");
        var quotas = new XmlDictionaryReaderQuotas { MaxDepth = 12, MaxArrayLength = 40 };
        var r = XmlDictionaryReader.CreateTextReader(bytes, quotas);
        quotas.MaxDepth = 13;
        r.MoveToStartElement("r", "urn:test");
        int h = r.Quotas.MaxDepth + r.Quotas.MaxArrayLength;
        r.ReadFullStartElement();
        h ^= Hash(r.ReadElementContentAsString());
        r.ReadEndElement();
        return x ^ h ^ (r.EOF ? 17 : 0) ^ (r.CanCanonicalize ? 23 : 0);
    }

    public static int Slice(int x)
    {
        var bytes = Encoding.UTF8.GetBytes("abc<r>123</r>Z");
        var r = XmlDictionaryReader.CreateTextReader(bytes, 3, bytes.Length - 4, XmlDictionaryReaderQuotas.Max);
        r.MoveToStartElement();
        int h = r.ReadElementContentAsInt();
        try { XmlDictionaryReader.CreateTextReader(bytes, 3, bytes.Length, XmlDictionaryReaderQuotas.Max); }
        catch (ArgumentOutOfRangeException) { h ^= 19; }
        return h ^ x;
    }

    public static int Arrays(int x)
    {
        var d = new XmlDictionary();
        var name = d.Add("n");
        var ns = d.Add("");
        var r = XmlDictionaryReader.CreateDictionaryReader(XmlReader.Create(new StringReader(
            "<r><n>7</n><n>-3</n><n>41</n><l>4294967296</l><l>-5</l></r>")));
        r.ReadStartElement();
        var ints = new int[5];
        int h = r.ReadArray("n", "", ints, 1, 1);
        h ^= r.ReadArray(name, ns, ints, 2, 3) * 17;
        var longs = new long[3];
        h ^= r.ReadArray("l", "", longs, 0, 1);
        h ^= r.ReadArray(d.Add("l"), ns, longs, 1, 2);
        return x ^ h ^ ints[1] ^ ints[2] ^ ints[3] ^ (int)(longs[0] >> 32) ^ (int)longs[1] ^ (int)r.NodeType;
    }

    public static int ReadArrays(int x)
    {
        var d = new XmlDictionary();
        var r = XmlDictionaryReader.CreateDictionaryReader(XmlReader.Create(new StringReader(
            "<r><a>1</a><a>2</a><b>5</b><l>100</l><m>-77</m></r>")));
        r.ReadStartElement();
        var a = r.ReadInt32Array("a", "");
        var b = r.ReadInt32Array(d.Add("b"), d.Add(""));
        var l = r.ReadInt64Array("l", "");
        var m = r.ReadInt64Array(d.Add("m"), d.Add(""));
        return x ^ a.Length ^ a[1] ^ b[0] ^ (int)l[0] ^ (int)m[0] ^ r.ReadInt32Array("none", "").Length;
    }

    public static int WriteArrays(int x)
    {
        var d = new XmlDictionary();
        var s = new StringBuilder();
        var w = XmlDictionaryWriter.CreateDictionaryWriter(XmlWriter.Create(s));
        var a = new int[3];
        a[0] = x; a[1] = -12; a[2] = 55;
        var b = new long[2];
        b[0] = 4294967296L; b[1] = -1;
        w.WriteStartElement("r");
        w.WriteArray("", "x", "", a, 1, 2);
        w.WriteArray("", d.Add("item"), d.Add(""), a, 0, 1);
        w.WriteArray("", "y", "", b, 1, 1);
        w.WriteArray("p", d.Add("n"), d.Add("urn:n"), b, 0, 2);
        w.WriteEndElement();
        w.Close();
        return Hash(s.ToString()) ^ x;
    }

    public static int Binary(int x)
    {
        var r = XmlDictionaryReader.CreateDictionaryReader(XmlReader.Create(new StringReader(
            "<r><a>AQIDBA==</a><b>0Aff</b><c>AgM=</c><d>4142</d></r>")));
        r.ReadStartElement();
        var a = r.ReadElementContentAsBase64();
        var b = r.ReadElementContentAsBinHex();
        r.ReadStartElement();
        var c = r.ReadContentAsBase64();
        r.ReadEndElement();
        r.ReadStartElement();
        var d = r.ReadContentAsBinHex();
        return x ^ a.Length ^ a[3] ^ b[1] ^ c[0] ^ d[1];
    }

    public static int Stream(int x)
    {
        var stream = new MemoryStream();
        var w = XmlWriter.Create(stream);
        w.WriteStartElement("r");
        w.WriteAttributeString("a", "A&B");
        w.WriteElementString("n", "café 茶");
        w.WriteEndElement();
        w.Flush();
        int h = (int)stream.Length;
        w.Close();
        var data = stream.ToArray();
        stream.Position = 0;
        var r = XmlReader.Create(stream);
        r.MoveToContent();
        h ^= Hash(r.GetAttribute("a"));
        r.Read();
        h ^= Hash(r.ReadElementContentAsString());
        r.Close();
        return x ^ h ^ Hash(Encoding.UTF8.GetString(data)) ^ (stream.CanRead ? 32 : 0);
    }

    public static int Unicode(int x)
    {
        var stream = new MemoryStream();
        var settings = new XmlWriterSettings { Encoding = Encoding.Unicode, CloseOutput = true };
        var w = XmlWriter.Create(stream, settings);
        w.WriteElementString("message", "café & 茶");
        int h = w.Settings.Encoding.CodePage;
        w.Close();
        if (stream.CanWrite) return -1;
        var bytes = stream.ToArray();
        var source = new MemoryStream(bytes);
        var r = XmlReader.Create(source, new XmlReaderSettings { CloseInput = true }, "urn:memory");
        h ^= Hash(r.BaseURI);
        r.MoveToContent();
        h ^= Hash(r.ReadElementContentAsString());
        r.Close();
        return h ^ x ^ Hash(Encoding.Unicode.GetString(bytes)) ^ (source.CanRead ? 113 : 7);
    }

    public static int LegacyStream(int x)
    {
        var stream = new MemoryStream();
        var w = new XmlTextWriter(stream, Encoding.UTF8);
        w.WriteStartElement("r");
        w.WriteString("value");
        w.WriteEndElement();
        w.Close();
        var bytes = stream.ToArray();
        var source = new MemoryStream(bytes);
        var table = new NameTable();
        var r = new XmlTextReader("urn:xml", source, table);
        int h = Hash(r.BaseURI) ^ (r.NameTable == table ? 19 : 0);
        r.Read();
        h ^= Hash(r.ReadElementString());
        r.Close();
        return x ^ h ^ Hash(Encoding.UTF8.GetString(bytes)) ^ (source.CanRead ? 17 : 0);
    }

    public static int ReaderStreams(int x)
    {
        var data = Encoding.UTF8.GetBytes("<a>hi</a>");
        var r = new XmlTextReader(new MemoryStream(data));
        var table = new NameTable();
        var b = new XmlTextReader(new MemoryStream(data), table);
        var c = new XmlTextReader("urn:demo", new MemoryStream(data));
        var d = XmlReader.Create(new MemoryStream(data), new XmlReaderSettings());
        r.Read();
        b.Read();
        c.Read();
        d.Read();
        return x ^ Hash(r.Name) ^ Hash(b.ReadString()) ^ Hash(c.BaseURI) ^ Hash(d.ReadOuterXml());
    }

    public static int DictionaryStream(int x)
    {
        var stream = new MemoryStream();
        var w = XmlDictionaryWriter.CreateTextWriter(stream, Encoding.UTF8, false);
        w.WriteStartElement("r");
        w.WriteElementString("a", "1<2&café");
        w.WriteStartElement("empty");
        w.WriteEndElement();
        w.WriteEndElement();
        w.Close();
        int h = Hash(Encoding.UTF8.GetString(stream.ToArray()));
        stream.Position = 0;
        var r = XmlDictionaryReader.CreateTextReader(stream, XmlDictionaryReaderQuotas.Max);
        r.MoveToStartElement();
        r.ReadStartElement();
        h ^= Hash(r.ReadElementContentAsString());
        r.Close();
        return x ^ h ^ (stream.CanRead ? 2 : 31);
    }

    public static int Compact(int x)
    {
        var a = new MemoryStream();
        var w = XmlDictionaryWriter.CreateTextWriter(a);
        w.WriteStartDocument();
        w.WriteElementString("r", "data");
        w.WriteEndDocument();
        w.Close();
        var b = new MemoryStream();
        var sink = XmlDictionaryWriter.CreateTextWriter(b, Encoding.UTF8);
        sink.WriteElementString("r", "word");
        sink.Close();
        int h = Hash(Encoding.UTF8.GetString(a.ToArray()));
        return h ^ Hash(Encoding.UTF8.GetString(b.ToArray())) ^ x ^ (a.CanWrite ? 4 : 0) ^ (b.CanWrite ? 8 : 0);
    }

    public static int Quotas(int x)
    {
        var limits = new XmlDictionaryReaderQuotas { MaxDepth = 1, MaxStringContentLength = 4, MaxArrayLength = 1 };
        int h = 0;
        var r = XmlDictionaryReader.CreateTextReader(Encoding.UTF8.GetBytes("<r><n/></r>"), limits);
        try { while (r.Read()) h += 2; } catch (XmlException) { h |= 1; }
        var s = XmlDictionaryReader.CreateTextReader(Encoding.UTF8.GetBytes("<r>abcdef</r>"), limits);
        s.MoveToStartElement();
        try { s.ReadElementContentAsString(); } catch (XmlException) { h |= 8; }
        try { s.Quotas.MaxDepth = 13; } catch (InvalidOperationException) { h |= 16; }
        var t = XmlDictionaryReader.CreateTextReader(Encoding.UTF8.GetBytes("<r>AQID</r>"), limits);
        t.MoveToStartElement();
        try { t.ReadElementContentAsBase64(); } catch (XmlException) { h |= 32; }
        return x ^ h;
    }

    public static int Duration(int x)
    {
        var s = new StringBuilder();
        var w = XmlDictionaryWriter.CreateDictionaryWriter(XmlWriter.Create(s));
        w.WriteStartElement("r");
        w.WriteValue(TimeSpan.FromTicks(41234567));
        w.WriteEndElement();
        w.Close();
        var r = XmlDictionaryReader.CreateDictionaryReader(XmlReader.Create(new StringReader(s.ToString())));
        r.MoveToStartElement();
        int h = (int)r.ReadElementContentAsTimeSpan().Ticks;
        var other = XmlDictionaryReader.CreateDictionaryReader(XmlReader.Create(new StringReader("<r>PT1M</r>")));
        other.ReadStartElement();
        return x ^ h ^ (int)other.ReadContentAsTimeSpan().Ticks ^ Hash(s.ToString());
    }

    public static int Chunks(int x)
    {
        var r = XmlDictionaryReader.CreateDictionaryReader(XmlReader.Create(new StringReader("<r>hello</r>")));
        r.ReadStartElement();
        var buffer = new char[5];
        int h = r.ReadContentAsChars(buffer, 1, 3);
        var b = XmlDictionaryReader.CreateDictionaryReader(XmlReader.Create(new StringReader("<b>AQID</b>")));
        b.ReadStartElement();
        var data = new byte[3];
        try { b.ReadValueAsBase64(data, 0, 2); }
        catch (NotSupportedException) { h ^= 97; }
        var source = XmlDictionaryReader.CreateTextReader(Encoding.UTF8.GetBytes("<b>AQID</b>"),
                                                         XmlDictionaryReaderQuotas.Max);
        source.ReadStartElement();
        h ^= source.ReadValueAsBase64(data, 0, 2);
        return x ^ h ^ buffer[1] ^ buffer[3] ^ data[1];
    }

    public static int Lookup(int x)
    {
        var r = XmlDictionaryReader.CreateDictionaryReader(XmlReader.Create(new StringReader("<q:item xmlns:q='u'/>")));
        r.MoveToStartElement();
        string[] words = new string[] { "absent", "item" };
        int h = r.IndexOfLocalName(words, "u");
        h ^= r.IndexOfLocalName(words, "v") * 5;
        return h ^ x;
    }

    public static int Limits(int x)
    {
        var q = new XmlDictionaryReaderQuotas { MaxNameTableCharCount = 32 };
        var r = XmlDictionaryReader.CreateTextReader(Encoding.UTF8.GetBytes("<r/>"), q);
        int h = r.Read() ? 1 : 0;
        try { h ^= Hash(r.Name); }
        catch (XmlException) { h ^= 2; }
        q.MaxNameTableCharCount = 100;
        r = XmlDictionaryReader.CreateTextReader(Encoding.UTF8.GetBytes("<root/>"), q);
        h ^= r.Read() ? 4 : 0;
        try { h ^= Hash(r.Name); }
        catch (XmlException) { h ^= 8; }
        q.MaxBytesPerRead = 3;
        r = XmlDictionaryReader.CreateTextReader(Encoding.UTF8.GetBytes("<r code='abc'/>"), q);
        try { h ^= r.Read() ? 16 : 0; }
        catch (XmlException) { h ^= 32; }
        return h ^ x;
    }

    public static int CompactUnicode(int x)
    {
        var stream = new MemoryStream();
        var w = XmlDictionaryWriter.CreateTextWriter(stream, Encoding.Unicode, false);
        w.WriteStartElement("r");
        w.WriteXmlnsAttribute(null, "urn:p");
        w.WriteEndElement();
        w.Close();
        return x ^ Hash(Encoding.Unicode.GetString(stream.ToArray()));
    }

    public static int GuidValues(int x)
    {
        var id = new Guid("00112233-4455-6677-8899-aabbccddeeff");
        var stream = new MemoryStream();
        var writer = XmlDictionaryWriter.CreateTextWriter(stream, Encoding.UTF8, false);
        writer.WriteStartElement("r");
        writer.WriteStartAttribute("id");
        writer.WriteValue(id);
        writer.WriteEndAttribute();
        writer.WriteValue(id);
        writer.WriteEndElement();
        writer.Close();
        var bytes = stream.ToArray();
        var reader = XmlDictionaryReader.CreateTextReader(bytes, XmlDictionaryReaderQuotas.Max);
        reader.MoveToStartElement();
        reader.MoveToAttribute("id");
        int h = reader.ReadContentAsGuid() == id ? 1 : 0;
        reader.MoveToElement();
        h ^= reader.ReadElementContentAsGuid() == id ? 2 : 0;
        return x ^ h ^ Hash(Encoding.UTF8.GetString(bytes));
    }

    public static int Blocks(int x)
    {
        var q = new XmlDictionaryReaderQuotas { MaxBytesPerRead = 8 };
        var stream = new MemoryStream(Encoding.UTF8.GetBytes("<r><x n='3'>one two three four</x></r>"));
        var r = XmlDictionaryReader.CreateTextReader(stream, q);
        r.ReadStartElement("r");
        r.MoveToStartElement("x");
        int h = Hash(r.GetAttribute("n"));
        return x ^ h ^ Hash(r.ReadElementContentAsString());
    }
}
