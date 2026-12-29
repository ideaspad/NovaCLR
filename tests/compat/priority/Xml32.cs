using System;
using System.Xml;
using System.Xml.Linq;

public static class Xml32Cases
{
    private static int Digest(string text)
    {
        if (text == null) return -1;
        int result = 11;
        for (int i = 0; i < text.Length; i++) result = unchecked(result * 31 + text[i]);
        return result;
    }

    public static int Namespaces(int x)
    {
        string uri = x < 0 ? "urn:books" : "";
        XNamespace ns = uri;
        XNamespace other = XNamespace.Get(uri);
        XNamespace missing = (string)null;
        var a = ns + "title";
        var b = XName.Get("title", uri);
        XName c = x < 0 ? "{urn:books}title" : "title";
        if (ns != other || missing != null || a != b || b != c || other.GetName("title") != a ||
            a.Namespace != ns || a.NamespaceName != ns.NamespaceName || a.LocalName != "title") return -1;
        if (XName.Get("title") == a && ns != XNamespace.None) return -2;
        if (XNamespace.Xml == XNamespace.Xmlns || XNamespace.Xml.GetName("lang") == XNamespace.Xmlns + "lang")
            return -3;
        return x ^ Digest(a.NamespaceName) ^ Digest(XNamespace.Xml.NamespaceName) ^
            Digest(XNamespace.Xmlns.NamespaceName);
    }

    public static int InvalidNames(int x)
    {
        int state = 0;
        try { _ = XName.Get("{}broken"); }
        catch (ArgumentException) { state |= 1; }
        try { _ = XNamespace.None + "bad:name"; }
        catch (XmlException) { state |= 2; }
        try { _ = XName.Get(null); }
        catch (ArgumentNullException) { state |= 4; }
        try { _ = XNamespace.Get(null); }
        catch (ArgumentNullException) { state |= 8; }
        return x ^ state;
    }

    public static int Attributes(int x)
    {
        var e = new XElement("item");
        e.SetAttributeValue("k", "hello");
        e.SetAttributeValue("q", x < 0 ? "x" : "y");
        var old = e.Attribute("k");
        var other = new XAttribute(old);
        other.SetValue("new");
        e.SetAttributeValue("k", "changed");
        if (e.FirstAttribute.Name != "k" || e.LastAttribute.Name != "q" ||
            old.NextAttribute.PreviousAttribute.Value != "changed" || old.IsNamespaceDeclaration ||
            other.Parent != null || old.Parent == null) return -1;
        int state = Digest((string)old) ^ Digest((string)other);
        old.Remove();
        if (old.Parent != null || old.NextAttribute != null || e.FirstAttribute.Name != "q") return -2;
        e.SetAttributeValue("q", null);
        if (e.LastAttribute != null || e.Attribute("q") != null) return -3;
        var ns = new XAttribute("xmlns", "urn:a");
        ns.Value = "urn:b";
        return x ^ state ^ (ns.IsNamespaceDeclaration ? 1 : 0) ^ Digest(ns.Value);
    }

    public static int Children(int x)
    {
        var parent = new XElement("root");
        parent.SetAttributeValue("key", "v");
        parent.SetElementValue("a", "1");
        parent.SetElementValue("b", x > 0 ? "2" : "3");
        var a = parent.Element("a");
        var b = parent.Element("b");
        a.Name = "field";
        b.SetValue("0");
        var copy = new XElement(parent);
        if (parent.FirstNode.NextNode.PreviousNode.Parent.Name != "root" ||
            parent.LastNode.NodeType != XmlNodeType.Element || a.Document != null ||
            b.BaseUri.Length != 0 || copy.FirstAttribute.Value != "v") return -1;
        parent.SetElementValue("field", "changed");
        parent.SetElementValue("b", null);
        if (b.Parent != null || copy.Element("field").Value != "1") return -2;
        int state = Digest(parent.Value) ^ Digest((string)copy);
        parent.RemoveAttributes();
        copy.RemoveAll();
        if (!copy.IsEmpty || copy.FirstAttribute != null || parent.FirstAttribute != null) return -3;
        a.Remove();
        if (!parent.IsEmpty) return -4;
        return x ^ state;
    }

    public static int Content(int x)
    {
        var a = new XElement("p", x < 0 ? "" : "text");
        if (a.IsEmpty) return -1;
        int result = Digest(a.ToString(SaveOptions.DisableFormatting));
        a.Value = "before";
        a.Add("after");
        a.AddFirst("prefix");
        result ^= Digest(a.Value);
        a.RemoveNodes();
        a.SetAttributeValue("id", "\"<&>\t");
        a.SetElementValue("body", x == 0 ? "<&>" : "word");
        return x ^ result ^ Digest(a.ToString(SaveOptions.DisableFormatting));
    }

    public static int NamespaceScope(int x)
    {
        XNamespace ns = "urn:n";
        var e = new XElement(ns + "entry");
        e.SetAttributeValue(XNamespace.Xmlns + "p", "urn:p");
        e.SetAttributeValue("xmlns", "urn:n");
        e.SetElementValue(ns + "child", x > 0 ? "yes" : "no");
        var child = e.Element(ns + "child");
        if (child.GetDefaultNamespace() != ns || child.GetNamespaceOfPrefix("p") != "urn:p" ||
            child.GetNamespaceOfPrefix("xml") != XNamespace.Xml ||
            e.GetPrefixOfNamespace("urn:p") != "p") return -1;
        return x ^ Digest(e.ToString(SaveOptions.DisableFormatting));
    }

    public static int Detached(int x)
    {
        var data = new XCData(x > 0 ? "abc" : "def");
        var copied = new XCData(data);
        data.Value = "new";
        var pi = new XProcessingInstruction("custom", "a");
        var second = new XProcessingInstruction(pi);
        pi.Target = "after";
        pi.Data = "b";
        int state = 0;
        try { second.Target = "XmL"; }
        catch (ArgumentException) { state = 7; }
        if (pi.NodeType != XmlNodeType.ProcessingInstruction || data.NodeType != XmlNodeType.CDATA)
            return -1;
        return x ^ state ^ Digest(copied.Value) ^ Digest(pi.Target) ^ Digest(second.Target) ^
            Digest(second.Data) ^ Digest(pi.Data) ^ Digest(data.ToString(SaveOptions.DisableFormatting));
    }

    public static int ParseTree(int x)
    {
        var e = XElement.Parse(x < 0 ? "<a x='&amp;'><b>hi&#65;</b><c/>tail</a>"
                                     : "<a x='v'><b>one<![CDATA[two]]></b><c></c>tail</a>");
        if (e.Element("c").IsEmpty != (x < 0) || e.Attribute("x").NodeType != XmlNodeType.Attribute)
            return -1;
        var copy = XElement.Parse(e.ToString(SaveOptions.DisableFormatting), LoadOptions.PreserveWhitespace);
        if (!XNode.DeepEquals(copy, e)) return -2;
        copy.Attribute("x").Value = "different";
        if (XNode.DeepEquals(copy, e)) return -3;
        return x ^ Digest(e.Value) ^ Digest((string)e.Attribute("x")) ^ Digest(e.Element("b").Value);
    }

    public static int Documents(int x)
    {
        var d = XDocument.Parse("<!--before--><root> <one/> </root><?end ok?>",
            x < 0 ? LoadOptions.PreserveWhitespace : LoadOptions.None);
        var e = d.Root;
        if (e.Document == null || e.Parent != null || e.NodeType != XmlNodeType.Element ||
            d.FirstNode.NodeType != XmlNodeType.Comment || d.LastNode.NodeType != XmlNodeType.ProcessingInstruction)
            return -1;
        var other = new XDocument(d);
        var blank = new XDocument();
        if (blank.Root != null) return -2;
        e.Remove();
        if (d.Root != null || e.Document != null || other.Root == null) return -3;
        return x ^ Digest(other.ToString(SaveOptions.DisableFormatting)) ^
            Digest(XDocument.Parse("<book>yes</book>").Root.Value);
    }

    public static int InvalidXml(int x)
    {
        int state = 0;
        try { _ = XElement.Parse("<x><y></x>"); }
        catch (XmlException) { state |= 1; }
        try { _ = XElement.Parse("<x a='a' a='b'/>"); }
        catch (XmlException) { state |= 2; }
        try { _ = XElement.Parse("<x>&unknown;</x>"); }
        catch (XmlException) { state |= 4; }
        try { _ = XElement.Parse("<x/><x/>"); }
        catch (XmlException) { state |= 8; }
        try { _ = XElement.Parse(null); }
        catch (ArgumentNullException) { state |= 16; }
        return x ^ state;
    }

    public static int NumericElements(int x)
    {
        var e = new XElement("n", x < 0 ? "-42" : "123");
        long sum = (int)e + (long)e;
        e.Value = x == 0 ? "12" : "43";
        sum += (uint)e + (long)(ulong)e;
        e.Value = "1.25";
        sum += (int)((float)e * 4) + (int)((double)e * 8) + (int)((decimal)e * 20);
        e.Value = x > 0 ? "True" : "0";
        if ((bool)e) sum += 7;
        e.Value = "PT1M12S";
        return x ^ (int)sum ^ (int)((TimeSpan)e).TotalSeconds;
    }

    public static int NumericAttributes(int x)
    {
        var a = new XAttribute("n", x < 0 ? "-42" : "123");
        long sum = (int)a + (long)a;
        a.Value = x == 0 ? "12" : "43";
        sum += (uint)a + (long)(ulong)a;
        a.Value = "1.25";
        sum += (int)((float)a * 4) + (int)((double)a * 8) + (int)((decimal)a * 20);
        a.Value = x > 0 ? "true" : "0";
        if ((bool)a) sum += 7;
        a.Value = "PT1M12S";
        return x ^ (int)sum ^ (int)((TimeSpan)a).TotalSeconds;
    }

    public static int InvalidValues(int x)
    {
        var e = new XElement("n", "2147483648");
        int state = 0;
        try { _ = (int)e; }
        catch (OverflowException) { state |= 1; }
        try { _ = (bool)e; }
        catch (FormatException) { state |= 2; }
        try { _ = (double)e.Attribute("missing"); }
        catch (ArgumentNullException) { state |= 4; }
        try { _ = (int)new XAttribute("value", "1.5"); }
        catch (FormatException) { state |= 8; }
        return x ^ state;
    }

    public static int NameAtoms(int x)
    {
        var table = new NameTable();
        if (table.Get("book") != null) return -1;
        var settings = new XmlReaderSettings { NameTable = table };
        var clone = settings.Clone();
        settings.Reset();
        if (settings.NameTable != null) return -2;
        var a = clone.NameTable.Add("book");
        var b = table.Add(x > 0 ? "page" : "book");
        if (clone.NameTable.Get(b) != b || table.Get(a) != a) return -3;
        int state = 0;
        try { table.Add(null); }
        catch (ArgumentNullException) { state |= 1; }
        try { table.Get(null); }
        catch (ArgumentNullException) { state |= 2; }
        return x ^ state ^ Digest(a) ^ Digest(b);
    }

    public static int PrefixBindings(int x)
    {
        var m = new XmlNamespaceManager(new NameTable());
        if (m.DefaultNamespace != "" || m.LookupNamespace("xml") != XNamespace.Xml.NamespaceName ||
            m.LookupNamespace("xmlns") != XNamespace.Xmlns.NamespaceName) return -1;
        m.AddNamespace("a", "outer");
        m.AddNamespace("", "default");
        m.PushScope();
        if (m.HasNamespace("a") || m.LookupNamespace("a") != "outer") return -2;
        m.AddNamespace("a", "inner");
        m.AddNamespace("b", "outer");
        if (m.LookupPrefix("outer") != "b" || !m.HasNamespace("a")) return -3;
        m.AddNamespace("", "");
        int state = m.HasNamespace("") ? 7 : 11;
        m.RemoveNamespace("a", x < 0 ? "inner" : "mismatch");
        state ^= Digest(m.LookupNamespace("a"));
        if (!m.PopScope() || m.PopScope() || m.LookupNamespace("b") != null ||
            m.NameTable.Get("inner") != "inner" || m.DefaultNamespace != "default") return -4;
        try { m.AddNamespace("xml", "wrong"); }
        catch (ArgumentException) { state ^= 27; }
        return x ^ state ^ Digest(m.LookupPrefix("outer"));
    }

    public static int ScopedMarkup(int x)
    {
        var e = XElement.Parse("<r xmlns='urn:a'><p:v p:attr='&#x41;' xmlns:p='urn:b'/></r>");
        var child = e.Element(XName.Get("v", "urn:b"));
        if (e.Name.NamespaceName != "urn:a" || child.GetNamespaceOfPrefix("p") != "urn:b" ||
            child.Attribute(XName.Get("attr", "urn:b")).Value != "A") return -1;
        int state = Digest(e.ToString(SaveOptions.DisableFormatting));
        var h = XElement.Parse("<x a=' A&#9;B '>&#x1F600; &lt;&amp;&gt;</x>");
        state ^= Digest(h.ToString(SaveOptions.DisableFormatting));
        try { _ = XElement.Parse("<a:unbound/>"); }
        catch (XmlException) { state ^= 7; }
        try { _ = XElement.Parse("<bad>&#0;</bad>"); }
        catch (XmlException) { state ^= 13; }
        return x ^ state;
    }
}
