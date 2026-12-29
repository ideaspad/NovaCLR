using System;
using System.IO;
using System.Xml;
using System.Xml.Linq;
using System.Xml.XPath;

public static class XmlNavigation32Cases
{
    const string Input = "<r xml:lang='fr' xmlns:q='urn:test' a='A&amp;B'><item id='a'>41</item><item id='b'>42</item><q:item q:key='&quot;'>43</q:item><empty/></r>";

    static int Hash(string s)
    {
        int h = 19;
        for (int i = 0; i < s.Length; i++) h = unchecked(31 * h + s[i]);
        return h;
    }

    public static int Walk(int x)
    {
        var n = new XPathDocument(new StringReader(Input)).CreateNavigator();
        if (n.NodeType != XPathNodeType.Root || !n.IsNode || n.CanEdit || !n.HasChildren || n.HasAttributes) return -1;
        if (!n.MoveToFirstChild() || !n.HasAttributes || n.IsEmptyElement || n.BaseURI != "") return -2;
        int h = Hash(n.Name) ^ Hash(n.Value) ^ Hash(n.XmlLang);
        if (!n.MoveToChild("item", "") || !n.MoveToNext("item", "urn:test")) return -3;
        h ^= Hash(n.Prefix) ^ Hash(n.NamespaceURI) ^ Hash(n.LocalName) ^ Hash(n.Name);
        if (!n.MoveToNext(XPathNodeType.Element) || !n.IsEmptyElement || n.MoveToNext()) return -4;
        if (!n.MoveToPrevious() || !n.MoveToFirst() || !n.MoveToChild(XPathNodeType.Text)) return -5;
        n.MoveToRoot();
        return h ^ x ^ (int)n.NodeType;
    }

    public static int Attributes(int x)
    {
        var n = new XPathDocument(new StringReader(Input)).CreateNavigator();
        n.MoveToFirstChild();
        int h = Hash(n.GetAttribute("a", "")) ^ Hash(n.GetAttribute("missing", ""));
        if (!n.MoveToFirstAttribute() || n.NodeType != XPathNodeType.Attribute) return -1;
        do { h = unchecked(h * 3 + Hash(n.Name) + Hash(n.Value)); } while (n.MoveToNextAttribute());
        if (!n.MoveToParent() || !n.MoveToChild("item", "urn:test") ||
            !n.MoveToAttribute("key", "urn:test")) return -2;
        return h ^ Hash(n.Value) ^ x;
    }

    public static int Copies(int x)
    {
        var a = new XPathDocument(new StringReader(Input)).CreateNavigator();
        var b = a.Clone();
        if (!a.IsSamePosition(b) || !b.MoveToFollowing("item", "")) return -1;
        int h = (int)a.ComparePosition(b);
        if (!a.IsDescendant(b) || !b.MoveToFollowing(XPathNodeType.Text) || !a.MoveTo(b)) return -2;
        if (!b.MoveToFollowing("item", "urn:test", null)) return -3;
        var end = b.CreateNavigator();
        if (a.MoveToFollowing("item", "urn:test", end) || !a.MoveToFollowing(XPathNodeType.Element, end)) return -4;
        var other = new XPathDocument(new StringReader("<r/>")).CreateNavigator();
        if (!a.MoveTo(other) || !a.IsSamePosition(other) || b.IsSamePosition(other)) return -5;
        return x ^ h ^ (int)b.ComparePosition(a) * 7 ^ (int)a.ComparePosition(other) * 19;
    }

    public static int Axes(int x)
    {
        var n = new XPathDocument(new StringReader(Input)).CreateNavigator();
        n.MoveToFirstChild();
        var it = n.SelectChildren(XPathNodeType.Element);
        int h = it.Count * 7 + it.CurrentPosition;
        if (!it.MoveNext()) return -1;
        var copy = it.Clone();
        while (copy.MoveNext()) h = unchecked(h * 13 + copy.CurrentPosition + Hash(copy.Current.Name));
        h ^= n.SelectChildren("item", "").Count + n.SelectDescendants(XPathNodeType.Text, true).Count * 3;
        h ^= n.SelectDescendants("item", "urn:test", false).Count * 97;
        it.Current.MoveToFirstChild();
        var a = it.Current.SelectAncestors(XPathNodeType.All, true);
        while (a.MoveNext()) h = unchecked(h * 19 + (int)a.Current.NodeType);
        return x ^ h ^ it.Current.SelectAncestors("r", "", false).Count;
    }

    public static int Scalar(int x)
    {
        var n = new XPathDocument(new StringReader("<r><i>-42</i><d>3.25</d><b>true</b></r>")).CreateNavigator();
        n.MoveToFollowing("i", "");
        int h = n.ValueAsInt + (int)n.ValueAsLong;
        n.MoveToNext();
        h ^= (int)(n.ValueAsDouble * 16);
        n.MoveToNext();
        return h ^ x ^ (n.ValueAsBoolean ? 97 : -1);
    }

    public static int Namespaces(int x)
    {
        var n = new XPathDocument(new StringReader(Input)).CreateNavigator();
        n.MoveToFollowing("item", "urn:test");
        int h = Hash(n.GetNamespace("q")) + Hash(n.LookupPrefix("urn:test")) + Hash(n.LookupNamespace("q"));
        if (n.GetNamespace("absent") != "" || n.LookupNamespace("absent") != null) return -1;
        if (!n.MoveToNamespace("q") || n.NodeType != XPathNodeType.Namespace) return -2;
        h ^= Hash(n.Name) ^ Hash(n.Value);
        if (!n.MoveToParent() || n.Name != "q:item") return -3;
        if (n.MoveToFirstNamespace(XPathNamespaceScope.Local)) return -4;
        n.MoveToParent();
        if (!n.MoveToFirstNamespace(XPathNamespaceScope.ExcludeXml)) return -5;
        do { h += Hash(n.LocalName); } while (n.MoveToNextNamespace(XPathNamespaceScope.ExcludeXml));
        n.MoveToParent();
        if (!n.MoveToFirstNamespace()) return -6;
        do { h ^= Hash(n.Value); } while (n.MoveToNextNamespace());
        return h ^ x;
    }

    public static int Path(int x)
    {
        var n = new XPathDocument(new StringReader(Input)).CreateNavigator();
        var list = n.Select("/r/item[@id]");
        int h = 0;
        while (list.MoveNext()) h = unchecked(h * 19 + list.Current.ValueAsInt);
        var a = n.SelectSingleNode(x < 0 ? "//item[2]/@id" : "/r/item[last()]/text()");
        h ^= Hash(a.Value) ^ n.Select("//item[@id='b']").Count;
        if (n.SelectSingleNode("//absent") != null || !a.Matches(x < 0 ? "@id" : "text()")) return -1;
        return x ^ h ^ n.Select("/r/*").Count;
    }

    public static int Context(int x)
    {
        var n = new XPathDocument(new StringReader(Input)).CreateNavigator();
        var mgr = new XmlNamespaceManager(n.NameTable);
        mgr.AddNamespace("p", "urn:test");
        var path = n.Compile("/r/p:item");
        path.SetContext(mgr);
        var copy = path.Clone();
        int h = Hash(copy.Expression) ^ (int)path.ReturnType;
        h ^= n.Select(copy).Count + n.Select("//p:item", mgr).Count;
        var one = n.SelectSingleNode(path);
        if (!one.Matches(copy)) return -1;
        h ^= Hash(one.Value) ^ Hash(n.SelectSingleNode("//p:item/@p:key", mgr).Value);
        var a = XPathExpression.Compile("//p:item", mgr);
        var b = XPathExpression.Compile("//item");
        return x ^ h ^ n.Select(a).Count ^ n.Select(b).Count;
    }

    public static int Invalid(int x)
    {
        var n = new XPathDocument(new StringReader(Input)).CreateNavigator();
        int h = 0;
        try { n.Select("//*[" ); } catch (XPathException) { h |= 1; }
        try { n.SelectSingleNode("//bad:item"); } catch (XPathException) { h |= 2; }
        try { n.Select("a///b"); } catch (XPathException) { h |= 4; }
        if (n.MoveToParent() || n.MoveToAttribute("x", "") || n.MoveToChild("absent", "") || n.MoveToId("absent")) return -1;
        return x ^ h ^ Hash(n.Value);
    }

    public static int Subtree(int x)
    {
        var r = XmlReader.Create(new StringReader("<r><t a='&lt;'>a&amp;b</t><v/></r>"));
        var n = new XPathDocument(r, XmlSpace.Default).CreateNavigator();
        n.MoveToFollowing("t", "");
        int h = Hash(n.OuterXml) ^ Hash(n.InnerXml);
        var sub = n.ReadSubtree();
        sub.Read();
        return x ^ h ^ Hash(sub.ReadElementContentAsString()) ^ (r.EOF ? 1024 : 0);
    }

    public static int FromReader(int x)
    {
        var r = XmlReader.Create(new StringReader("<r><v>1</v><!--test--><?info ok?></r>"));
        var n = new XPathDocument(r).CreateNavigator();
        var it = n.Select("/r/node()");
        int h = 7;
        while (it.MoveNext()) h = unchecked(h * 3 + Hash(it.Current.Name) + Hash(it.Current.Value) + (int)it.Current.NodeType);
        return h ^ x;
    }

    public static int FromLinq(int x)
    {
        var doc = XDocument.Parse(Input);
        var n = doc.CreateNavigator();
        var a = doc.XPathSelectElement("/r/item[1]");
        var table = new NameTable();
        var b = a.CreateNavigator(table);
        var mgr = new XmlNamespaceManager(table);
        mgr.AddNamespace("p", "urn:test");
        var c = doc.XPathSelectElement("//p:item", mgr);
        return x ^ b.ValueAsInt ^ Hash(c.Value) ^ Hash(n.Value);
    }

    public static int Rebound(int x)
    {
        var n = new XPathDocument(new StringReader("<r xmlns='urn:d' xmlns:x='a'><m xmlns:x='b'><x:p x:k='7'/></m><x:p/></r>")).CreateNavigator();
        var context = new XmlNamespaceManager(n.NameTable);
        context.AddNamespace("d", "urn:d");
        context.AddNamespace("b", "b");
        if (n.Select("/r").Count != 0 || n.Select("/d:r/d:m/b:p", context).Count != 1) return -1;
        var i = n.SelectSingleNode("//b:p", context);
        int h = Hash(i.GetNamespace("x")) ^ Hash(i.LookupNamespace("")) ^ Hash(i.GetAttribute("k", "b"));
        if (i.MoveToNamespace("missing") || !i.MoveToNamespace("x")) return -2;
        var copy = i.Clone();
        if (!i.IsSamePosition(copy) || !i.MoveToParent() || i.IsSamePosition(copy)) return -3;
        return h ^ Hash(copy.Value) ^ x;
    }

    public static int Whitespace(int x)
    {
        var source = "<r> <a xml:space='preserve'>   </a><b>1<![CDATA[<&]]>2</b>  </r>";
        var n = new XPathDocument(new StringReader(source)).CreateNavigator();
        var a = n.SelectSingleNode("//a");
        int h = Hash(a.Value);
        if (!a.MoveToFirstChild()) return -1;
        h ^= (int)a.NodeType * 23;
        var b = n.SelectSingleNode("//b");
        h ^= Hash(b.OuterXml) ^ Hash(b.InnerXml);
        if (!b.MoveToFirstChild() || b.MoveToNext()) return -2;
        h ^= Hash(b.Value);
        var other = new XPathDocument(XmlReader.Create(new StringReader(source)), XmlSpace.Preserve).CreateNavigator();
        return x ^ h ^ other.Select("/r/text()").Count ^ Hash(other.Value);
    }

    public static int Serialize(int x)
    {
        var n = new XPathDocument(new StringReader("<r xmlns:q='urn:q'><q:v q:k='a&amp;b'>1&lt;2</q:v><next/></r>")).CreateNavigator();
        n.MoveToFirstChild();
        int h = Hash(n.InnerXml) ^ Hash(n.OuterXml);
        n.MoveToFirstChild();
        h = unchecked(17 * h + Hash(n.OuterXml));
        var output = new StringWriter();
        var writer = XmlWriter.Create(output, new XmlWriterSettings { OmitXmlDeclaration = true });
        n.WriteSubtree(writer);
        writer.Close();
        h ^= Hash(output.ToString());
        n.MoveToFirstAttribute();
        return h ^ Hash(n.InnerXml) ^ Hash(n.OuterXml) ^ x;
    }

    public static int IteratorOrder(int x)
    {
        var n = new XPathDocument(new StringReader("<r><a><b/><c id='3'/></a><e/><f><b/></f></r>")).CreateNavigator();
        int h = 7;
        var all = n.Select("//*");
        while (all.MoveNext()) h = unchecked(h * 11 + Hash(all.Current.Name));
        var parents = n.Select("//b/..");
        while (parents.MoveNext()) h = unchecked(h * 13 + Hash(parents.Current.Name));
        var found = n.SelectSingleNode("/r/a[c]/c[@id='3']");
        if (found == null || found.SelectSingleNode(".").Name != "c") return -1;
        return x ^ h ^ n.Select("/r/*/*[1]").Count;
    }

    public static int IteratorEdges(int x)
    {
        var n = new XPathDocument(new StringReader("<r><a/><b/><c/></r>")).CreateNavigator();
        var empty = n.Select("//none");
        if (empty.Count != 0 || empty.MoveNext()) return -1;
        var it = n.Select("/r/*");
        var copy = it.Clone();
        if (!it.MoveNext() || !it.MoveNext() || !copy.MoveNext()) return -2;
        var current = it.Current;
        int h = Hash(it.Current.Name) ^ Hash(copy.Current.Name);
        while (it.MoveNext()) h ^= Hash(it.Current.Name);
        if (it.MoveNext()) return -3;
        return x ^ h ^ Hash(current.Name) ^ it.CurrentPosition * 7 ^ it.Count;
    }

    public static int Interface(int x)
    {
        var source = XDocument.Parse("<doc><x>78</x></doc>");
        var a = source.ToXPathNavigable().CreateNavigator();
        var item = a.SelectSingleNode("/doc/x");
        XPathItem value = item;
        return x ^ value.ValueAsInt ^ Hash(value.Value) ^ (value.IsNode ? 37 : -1);
    }

    public static int Predicates(int x)
    {
        var n = new XPathDocument(new StringReader("<r xmlns:v='urn:v'><a><b v:i='1'>x</b><b v:i='2'>y</b></a><a><b v:i='3'>z</b></a></r>")).CreateNavigator();
        var ns = new XmlNamespaceManager(n.NameTable);
        ns.AddNamespace("p", "urn:v");
        var path = XPathExpression.Compile("/child::r/descendant::b[@p:i][position()=2]/attribute::p:i");
        IXmlNamespaceResolver resolver = ns;
        path.SetContext(resolver);
        if (resolver.LookupNamespace("p") != "urn:v" || resolver.LookupPrefix("urn:v") != "p") return -1;
        int h = Hash(n.SelectSingleNode(path).Value);
        h ^= n.Select("//b[1]").Count * 7 ^ n.Select("//b[.='x']").Count * 13;
        h ^= n.Select("/r/a[b='z']/self::a/b[text()='z']/parent::a").Count * 29;
        h ^= Hash(n.SelectSingleNode("/r/descendant::b[position()=last()]").Value);
        return x ^ h;
    }

    public static int Literal(int x)
    {
        var n = new XPathDocument(new StringReader("<r><b id='x]y/z'>x&amp;y</b><b id='z'>last</b></r>")).CreateNavigator();
        var t = n.SelectSingleNode("/r/b[@id='x]y/z'][.='x&y']");
        int h = Hash(t.Value);
        try { XPathExpression.Compile("/*[@id=]"); } catch (XPathException) { h ^= 2; }
        try { XPathExpression.Compile("/*[1 2]"); } catch (XPathException) { h ^= 4; }
        try { XPathExpression.Compile("/r/b[@id='z]"); } catch (XPathException) { h ^= 8; }
        return x ^ h;
    }

    public static int Filtered(int x)
    {
        var settings = new XmlReaderSettings { IgnoreComments = true, IgnoreProcessingInstructions = true, IgnoreWhitespace = true };
        var r = XmlReader.Create(new StringReader("<r>  <q:item xmlns:q='u' code='7'>1<!--skip--><?ignore data?>3</q:item>  </r>"), settings, "urn:memory");
        var n = new XPathDocument(r, XmlSpace.Preserve).CreateNavigator();
        if (n.NameTable.Get("item") != "item" || n.NameTable.Get("code") != "code") return -1;
        int h = Hash(n.BaseURI) ^ n.Select("//node()").Count;
        var item = n.SelectSingleNode("/r/*");
        if (item.SelectChildren(XPathNodeType.Text).Count != 1) return -2;
        return x ^ h ^ item.ValueAsInt ^ Hash(item.OuterXml);
    }
}
