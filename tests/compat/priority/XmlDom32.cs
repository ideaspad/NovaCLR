using System;
using System.IO;
using System.Xml;
using System.Xml.XPath;

public static class XmlDom32Cases
{
    const string Source = "<r xmlns:p='urn:p' id='a&amp;b'><p:n p:key='1'>text</p:n><v/><v>two</v></r>";

    static int Hash(string s)
    {
        int h = 23;
        for (int i = 0; i < s.Length; i++) h = unchecked(31 * h + s[i]);
        return h;
    }

    public static int Load(int x)
    {
        var doc = new XmlDocument();
        doc.LoadXml(Source);
        var root = doc.DocumentElement;
        if (doc.Name != "#document" || doc.OwnerDocument != null || doc.ParentNode != null ||
            root.Name != "r" || root.NodeType != XmlNodeType.Element || root.OwnerDocument != doc ||
            root.ParentNode != doc || !doc.HasChildNodes || doc.IsReadOnly || root.IsReadOnly) return -1;
        int h = Hash(doc.InnerText) ^ Hash(root.InnerXml) ^ Hash(doc.OuterXml);
        var n = root.FirstChild;
        if (n.Prefix != "p" || n.LocalName != "n" || n.NamespaceURI != "urn:p") return -2;
        if (n.NextSibling.PreviousSibling != n || root.LastChild.InnerText != "two" || root.Value != null) return -3;
        return h ^ Hash(n.Name) ^ Hash(n.OuterXml) ^ x;
    }

    public static int Namespace(int x)
    {
        var doc = new XmlDocument(new NameTable());
        doc.LoadXml(Source);
        var n = doc["r"]["n", "urn:p"];
        var key = n.GetAttributeNode("key", "urn:p");
        if (key == null || key.OwnerElement != n || key.ParentNode != null || !key.Specified) return -1;
        if (!n.HasAttribute("p:key") || !n.HasAttribute("key", "urn:p") || n.HasAttribute("key")) return -2;
        int h = Hash(key.Name) ^ Hash(key.Value) ^ Hash(n.GetNamespaceOfPrefix("p")) ^ Hash(n.GetPrefixOfNamespace("urn:p"));
        return x ^ h ^ Hash(n.GetAttribute("key", "urn:p")) ^ Hash(doc.NameTable.Get("key"));
    }

    public static int Create(int x)
    {
        var doc = new XmlDocument();
        var root = doc.CreateElement("root");
        doc.AppendChild(root);
        var n = doc.CreateElement("p", "part", "urn:p");
        var attr = doc.CreateAttribute("key");
        attr.Value = x < 0 ? "a\"b" : "<&";
        if (n.SetAttributeNode(attr) != attr) return -1;
        n.InnerText = "T<&>";
        root.AppendChild(n);
        var more = doc.CreateElement("leaf", "urn:d");
        root.PrependChild(more);
        more.InnerText = "x";
        return x ^ Hash(doc.OuterXml) ^ Hash(n.InnerText) ^ Hash(attr.OuterXml);
    }

    public static int Replace(int x)
    {
        var doc = new XmlDocument();
        doc.LoadXml("<r><a/><b/><c/></r>");
        var root = doc.DocumentElement;
        var list = root.ChildNodes;
        if (list.Count != 3 || list[1].Name != "b" || list.Item(-1) != null) return -1;
        var q = doc.CreateElement("q");
        root.InsertAfter(q, root.FirstChild);
        root.InsertBefore(doc.CreateTextNode("hi"), q);
        int h = list.Count + Hash(root.InnerXml);
        var old = root.ReplaceChild(doc.CreateComment("ok"), q);
        if (old.ParentNode != null || old.OwnerDocument != doc) return -2;
        root.RemoveChild(root.LastChild);
        root.AppendChild(root.FirstChild);
        h ^= Hash(root.InnerXml);
        root.RemoveAll();
        return h ^ list.Count ^ x;
    }

    public static int Fields(int x)
    {
        var doc = new XmlDocument();
        doc.LoadXml("<r a='1' b='2'/>");
        var r = doc.DocumentElement;
        var fields = r.Attributes;
        if (fields.Count != 2 || fields[0].Name != "a" || fields["b"].Value != "2") return -1;
        r.SetAttribute("q", "hi");
        var p = r.SetAttributeNode("k", "u");
        p.Value = "3";
        if (fields["k", "u"] != p || fields.GetNamedItem("q").Value != "hi") return -2;
        var removed = r.RemoveAttributeNode(p);
        if (removed.OwnerElement != null || removed.OwnerDocument != doc) return -3;
        int h = Hash(r.RemoveAttributeAt(1).Name) ^ Hash(r.GetAttribute("q"));
        r.RemoveAttribute("a");
        r.RemoveAttribute("other", "urn:q");
        if (!r.HasAttributes || fields.Count != 1) return -4;
        r.RemoveAllAttributes();
        return h ^ x ^ fields.Count ^ Hash(r.OuterXml);
    }

    public static int Collection(int x)
    {
        var doc = new XmlDocument();
        var root = doc.CreateElement("r");
        var fields = root.Attributes;
        var a = doc.CreateAttribute("a");
        var b = doc.CreateAttribute("b");
        var c = doc.CreateAttribute("c");
        fields.Append(a);
        fields.Prepend(b);
        fields.InsertBefore(c, a);
        fields.InsertAfter(doc.CreateAttribute("d"), b);
        int h = Hash(root.OuterXml) ^ Hash(fields.Item(2).Name);
        if (fields.Remove(c) != c || fields.RemoveAt(0) != b) return -1;
        var old = fields.SetNamedItem(doc.CreateAttribute("a"));
        h ^= Hash(old.Name) ^ Hash(fields.RemoveNamedItem("d").Name);
        fields.RemoveAll();
        return x ^ h ^ fields.Count;
    }

    public static int Text(int x)
    {
        var doc = new XmlDocument();
        var root = doc.CreateElement("r");
        var text = doc.CreateTextNode("alpha");
        root.AppendChild(text);
        text.AppendData("beta");
        text.InsertData(1, "++");
        text.DeleteData(3, 2);
        text.ReplaceData(0, 1, "X");
        int h = Hash(text.Substring(2, 20)) ^ text.Length ^ Hash(text.Data);
        var rest = text.SplitText(3);
        if (rest.PreviousSibling != text || rest.ParentNode != root) return -1;
        rest.Data = "z&";
        h ^= Hash(root.InnerXml);
        root.Normalize();
        return x ^ h ^ root.ChildNodes.Count ^ Hash(root.FirstChild.Value);
    }

    public static int Leaves(int x)
    {
        var doc = new XmlDocument();
        var root = doc.CreateElement("r");
        doc.AppendChild(root);
        var p = doc.CreateProcessingInstruction("id", "n='v'");
        p.Data = "new";
        root.AppendChild(p);
        var a = doc.CreateCDataSection("x<y");
        root.AppendChild(a);
        root.AppendChild(doc.CreateComment("here"));
        root.AppendChild(doc.CreateWhitespace(" \t"));
        root.AppendChild(doc.CreateSignificantWhitespace(" "));
        return x ^ Hash(root.OuterXml) ^ Hash(root.InnerText) ^ Hash(p.Target) ^ Hash(p.Data) ^ (int)a.NodeType;
    }

    public static int Fragment(int x)
    {
        var doc = new XmlDocument();
        doc.LoadXml("<root/>");
        var r = doc.DocumentElement;
        var f = doc.CreateDocumentFragment();
        f.InnerXml = "<a/><b/>hi&amp;";
        int h = Hash(f.Name) ^ Hash(f.InnerXml);
        var first = r.AppendChild(f);
        if (first.Name != "a" || f.HasChildNodes) return -1;
        h ^= Hash(r.OuterXml);
        r.InnerXml = "<child>x&amp;y</child>";
        return x ^ h ^ Hash(r.InnerText) ^ Hash(r.InnerXml);
    }

    public static int Import(int x)
    {
        var src = new XmlDocument();
        src.LoadXml("<t key='1'><q>old</q></t>");
        var dst = new XmlDocument();
        var copy = dst.ImportNode(src.DocumentElement, true);
        dst.AppendChild(copy);
        if (copy.OwnerDocument != dst || copy.FirstChild.OwnerDocument != dst) return -1;
        var shallow = copy.CloneNode(false);
        var deep = copy.Clone();
        copy.FirstChild.InnerText = "new";
        return x ^ Hash(dst.OuterXml) ^ Hash(shallow.OuterXml) ^ Hash(deep.OuterXml);
    }

    public static int Select(int x)
    {
        var doc = new XmlDocument();
        doc.LoadXml(Source);
        var manager = new XmlNamespaceManager(doc.NameTable);
        manager.AddNamespace("q", "urn:p");
        var children = doc.SelectNodes("/r/v");
        var selected = doc.SelectSingleNode("//q:n", manager);
        if (children.Count != 2 || selected != doc.DocumentElement.FirstChild) return -1;
        selected.InnerText = x < 0 ? "a" : "b";
        int h = Hash(doc.SelectSingleNode("/r/v[2]").InnerText);
        h ^= doc.SelectNodes("//q:n/@q:key", manager).Count * 3;
        var all = doc.GetElementsByTagName("*");
        h ^= all.Count ^ doc.GetElementsByTagName("n", "urn:p").Count * 19;
        var r = doc.DocumentElement;
        r.AppendChild(doc.CreateElement("v"));
        return h ^ x ^ r.GetElementsByTagName("v").Count ^ r.GetElementsByTagName("*", "*").Count * 11 ^ Hash(doc.InnerText);
    }

    public static int Errors(int x)
    {
        var a = new XmlDocument();
        var b = new XmlDocument();
        a.LoadXml("<r><a/></r>");
        int h = 0;
        try { a.DocumentElement.AppendChild(b.CreateElement("fail")); } catch (ArgumentException) { h |= 1; }
        try { a.AppendChild(a.CreateElement("second")); } catch (InvalidOperationException) { h |= 2; }
        try { a.DocumentElement.FirstChild.AppendChild(a.DocumentElement); } catch (ArgumentException) { h |= 4; }
        try { a.DocumentElement.RemoveChild(a.CreateTextNode("gone")); } catch (ArgumentException) { h |= 8; }
        try { a.CreateWhitespace("bad"); } catch (ArgumentException) { h |= 16; }
        try { a.DocumentElement.InnerXml = "<broken>"; } catch (XmlException) { h |= 32; }
        return x ^ h;
    }

    public static int Implementation(int x)
    {
        var names = new NameTable();
        var impl = new XmlImplementation(names);
        var doc = impl.CreateDocument();
        if (doc.Implementation != impl || doc.NameTable != names) return -1;
        doc.PreserveWhitespace = x < 0;
        doc.Load(new StringReader("<r>  <c/>  </r>"));
        int h = doc.DocumentElement.ChildNodes.Count * 7 ^ Hash(doc.BaseURI);
        if (doc.PreserveWhitespace) h ^= 71;
        if (impl.HasFeature("XML", "1.0") && doc.Supports("xml", "2.0")) h ^= 13;
        if (new XmlImplementation().HasFeature("DOM", "1.0")) h ^= 17;
        return x ^ h ^ Hash(doc.OuterXml);
    }

    public static int Declaration(int x)
    {
        var doc = new XmlDocument();
        var decl = doc.CreateXmlDeclaration("1.0", "utf-8", null);
        doc.AppendChild(decl);
        decl.Standalone = x < 0 ? "yes" : "no";
        decl.Encoding = "utf-16";
        var root = doc.CreateElement("root");
        doc.AppendChild(root);
        int h = Hash(decl.Version) ^ Hash(decl.Standalone) ^ Hash(decl.Encoding) ^ Hash(decl.Value);
        h ^= Hash(doc.OuterXml);
        var copy = new XmlDocument();
        copy.LoadXml(doc.OuterXml);
        return h ^ Hash(copy.FirstChild.Value) ^ x ^ (int)copy.FirstChild.NodeType;
    }

    public static int Empty(int x)
    {
        var doc = new XmlDocument();
        var root = doc.CreateElement("r");
        int h = root.IsEmpty ? 1 : 0;
        root.IsEmpty = false;
        h ^= Hash(root.OuterXml);
        root.AppendChild(doc.CreateComment("data"));
        root.IsEmpty = true;
        if (root.HasChildNodes || !root.IsEmpty) return -1;
        root.InnerText = "";
        h ^= Hash(root.InnerXml);
        root.InnerXml = "<v/><v/><v/>";
        root.RemoveAll();
        return h ^ x ^ Hash(root.OuterXml);
    }

    public static int AttributeValue(int x)
    {
        var doc = new XmlDocument();
        var e = doc.CreateElement("r");
        var attr = doc.CreateAttribute("p", "field", "u");
        attr.Value = "a&b";
        e.Attributes.Append(attr);
        attr.Prefix = "q";
        if (attr.FirstChild.Value != "a&b" || attr.OwnerElement != e) return -1;
        attr.InnerXml = "1&lt;2";
        attr.AppendChild(doc.CreateTextNode("!"));
        int h = Hash(attr.InnerText) ^ Hash(attr.InnerXml) ^ Hash(attr.OuterXml);
        h ^= Hash(e.OuterXml);
        var a = doc.CreateAttribute("n", "u");
        e.Attributes.Append(a);
        a.Value = "ok";
        if (e.Attributes.GetNamedItem("n", "u") != a) return -2;
        if (e.Attributes.RemoveNamedItem("n", "u") != a) return -3;
        return h ^ x ^ Hash(e.RemoveAttributeNode("field", "u").Value);
    }

    public static int Prefixes(int x)
    {
        var doc = new XmlDocument();
        var e = doc.CreateElement("p:r", "urn:r");
        e.Prefix = "q";
        string a = e.SetAttribute("n", "urn:other", "v");
        if (e.Prefix != "q" || e.LocalName != "r" || a != "v") return -1;
        int h = Hash(e.Name) ^ Hash(e.GetAttribute("n", "urn:other"));
        e.RemoveAttribute("n", "urn:other");
        var attr = doc.CreateAttribute("k");
        attr.Value = "first";
        e.SetAttributeNode(attr);
        var repl = doc.CreateAttribute("k");
        repl.InnerText = "second";
        var previous = e.SetAttributeNode(repl);
        if (previous != attr || attr.OwnerElement != null) return -2;
        return x ^ h ^ Hash(e.OuterXml);
    }

    public static int ChildIdentity(int x)
    {
        var doc = new XmlDocument();
        var root = doc.CreateElement("r");
        var a = doc.CreateTextNode("x");
        var b = doc.CreateTextNode("y");
        root.AppendChild(a);
        root.AppendChild(b);
        int h = b.PreviousText == a ? 3 : 5;
        var l = root.ChildNodes;
        var c = doc.CreateTextNode("z");
        root.InsertAfter(c, null);
        if (l[0] != c || l[1] != a) return -1;
        var d = doc.CreateTextNode("w");
        root.InsertBefore(d, null);
        if (l[3] != d || d.PreviousText != b) return -2;
        var copy = root.CloneNode(false);
        h ^= Hash(copy.OuterXml);
        return x ^ h ^ Hash(root.InnerText);
    }

    public static int Writable(int x)
    {
        var doc = new XmlDocument();
        doc.LoadXml("<r><a>before</a><b/></r>");
        var n = doc.CreateNavigator();
        if (!n.CanEdit || !n.MoveToFirstChild()) return -1;
        n.CreateAttribute("", "id", "", "abc");
        var a = n.SelectSingleNode("a");
        a.SetValue("x&y");
        a.InsertElementBefore("", "head", "", "A");
        a.InsertElementAfter("", "tail", "", "B");
        n.AppendChildElement("", "end", "", "C");
        n.PrependChildElement("", "start", "", "D");
        int h = Hash(doc.OuterXml);
        var b = n.SelectSingleNode("b");
        b.DeleteSelf();
        if (b.Name != "r" || doc.DocumentElement["b"] != null) return -2;
        return h ^ x ^ Hash(doc.InnerText) ^ Hash(n.OuterXml);
    }

    public static int WriteFragments(int x)
    {
        var doc = new XmlDocument();
        doc.LoadXml("<r xmlns:p='v'><a/></r>");
        var n = doc.DocumentElement.CreateNavigator();
        n.AppendChild("<p:b>one</p:b>");
        n.PrependChild("<head/>");
        n.MoveToChild("a", "");
        n.InsertAfter("<middle/>");
        n.InsertBefore("<left/>");
        n.InnerXml = "<c>text</c>";
        int h = Hash(doc.InnerXml);
        n.ReplaceSelf("<new/>");
        return x ^ h ^ Hash(doc.OuterXml) ^ Hash(n.Name);
    }

    public static int ReadOnly(int x)
    {
        var n = new XPathDocument(new StringReader("<r><a>test</a></r>")).CreateNavigator();
        n.MoveToFirstChild();
        int h = 0;
        try { n.SetValue("no"); } catch (NotSupportedException) { h |= 1; }
        try { n.AppendChild("<n/>"); } catch (NotSupportedException) { h |= 2; }
        try { n.DeleteSelf(); } catch (NotSupportedException) { h |= 4; }
        return x ^ h ^ Hash(n.Value);
    }

    public static int NodeReader(int x)
    {
        var doc = new XmlDocument();
        doc.LoadXml("<r lang='en'><x>hello</x><e/></r>");
        using var n = new XmlNodeReader(doc.DocumentElement);
        if (!n.Read() || n.Name != "r" || n.AttributeCount != 1 || !n.MoveToFirstAttribute()) return -1;
        int h = Hash(n.Name) ^ Hash(n.Value);
        if (!n.MoveToElement() || !n.Read() || n.Name != "x") return -2;
        h ^= Hash(n.ReadElementContentAsString());
        n.Skip();
        return x ^ h ^ (int)n.NodeType ^ (n.CanReadBinaryContent ? 32 : 0) ^ (n.CanResolveEntity ? 4 : 0);
    }

    public static int WriteNodes(int x)
    {
        var doc = new XmlDocument();
        doc.LoadXml("<r a='&lt;'><x>hi</x><!--a--></r>");
        var buffer = new StringWriter();
        var w = XmlWriter.Create(buffer, new XmlWriterSettings { OmitXmlDeclaration = true });
        w.WriteStartElement("wrap");
        doc.DocumentElement.WriteTo(w);
        doc.DocumentElement.WriteContentTo(w);
        w.WriteEndElement();
        w.Close();
        return x ^ Hash(buffer.ToString());
    }

    public static int CreateKinds(int x)
    {
        var doc = new XmlDocument();
        var root = doc.CreateNode(XmlNodeType.Element, "root", "");
        doc.AppendChild(root);
        var child = doc.CreateNode(XmlNodeType.Element, "p", "part", "urn:n");
        root.AppendChild(child);
        var data = doc.CreateNode("text", "", "");
        data.Value = x < 0 ? "negative" : "<ok>";
        child.AppendChild(data);
        var comment = doc.CreateNode("comment", "", "");
        comment.Value = "note";
        root.InsertAfter(comment, child);
        return x ^ Hash(doc.OuterXml) ^ (int)comment.NodeType;
    }

    public static int LoadReader(int x)
    {
        var doc = new XmlDocument();
        var reader = XmlReader.Create(new StringReader("<r><a>1</a><!--hidden--><b>2</b></r>"),
                                      new XmlReaderSettings { IgnoreComments = true });
        doc.Load(reader);
        if (!reader.EOF || doc.DocumentElement.ChildNodes.Count != 2) return -1;
        var sink = new StringWriter();
        var writer = XmlWriter.Create(sink, new XmlWriterSettings { OmitXmlDeclaration = true });
        doc.Save(writer);
        writer.Close();
        return x ^ Hash(doc.InnerText) ^ Hash(sink.ToString());
    }

    public static int ReaderPosition(int x)
    {
        var doc = new XmlDocument();
        var reader = XmlReader.Create(new StringReader("<r><a id='5'>text</a><b/></r>"));
        reader.Read();
        reader.Read();
        var a = doc.ReadNode(reader);
        if (a.OwnerDocument != doc || a.ParentNode != null || reader.Name != "b") return -1;
        var b = doc.ReadNode(reader);
        var root = doc.CreateElement("root");
        root.AppendChild(a);
        root.AppendChild(b);
        return x ^ Hash(root.OuterXml) ^ (int)reader.NodeType;
    }

    public static int Preserved(int x)
    {
        var doc = new XmlDocument();
        doc.LoadXml("<r> <a xml:space='preserve'>   </a><b>  </b></r>");
        var node = doc.DocumentElement["a"].FirstChild;
        if (node == null || node.NodeType != XmlNodeType.SignificantWhitespace) return -1;
        int h = Hash(doc.OuterXml);
        doc.DocumentElement["a"].InnerXml = " <c/> ";
        return h ^ x ^ Hash(doc.InnerText);
    }
}
