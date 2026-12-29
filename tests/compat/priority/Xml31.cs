using System;
using System.Runtime.Serialization;
using System.Xml;
using System.Xml.Linq;
using System.Xml.Serialization;

public static class Xml31Cases
{
    public static int Dictionary(int x)
    {
        var d = new XmlDictionary(x & 3);
        var other = new XmlDictionary();
        var name = d.Add("root");
        var ns = d.Add(x < 0 ? "root" : "urn:other");
        var same = d.Add("root");
        var word = other.Add("urn:other");
        var empty = XmlDictionaryString.Empty;
        var settings = new DataContractSerializerSettings();
        settings.RootName = same;
        settings.RootNamespace = ns;
        int result = settings.RootName.Value.Length + 7 * settings.RootNamespace.Value.Length +
            31 * name.Key + 13 * ns.Key + 17 * same.Key + 29 * word.Key +
            empty.Key + empty.Value.Length;
        settings.RootName = null;
        return settings.RootName == null ? unchecked(result + x) : -1;
    }

    public static int InvalidWords(int x)
    {
        var d = new XmlDictionary();
        int state = 0;
        try { d.Add(null); }
        catch (ArgumentNullException) { state |= 1; }
        try { _ = new XmlDictionary(-1); }
        catch (ArgumentOutOfRangeException) { state |= 2; }
        return unchecked(x + state + 13 * d.Add("").Key + 23 * d.Add("second").Key);
    }

    public static int QualifiedNames(int x)
    {
        var a = new XmlQualifiedName();
        var b = new XmlQualifiedName(x == 0 ? null : "local");
        var c = new XmlQualifiedName(b.Name, x < 0 ? "urn:a" : null);
        var e = new XmlQualifiedName(null, "other");
        if (!a.IsEmpty || e.IsEmpty || a == null || b == null || c == null) return -1;
        return unchecked(x + (a == b ? 1 : 2) + (c != b ? 5 : 9) +
            11 * c.Name.Length + 3 * c.Namespace.Length + XmlQualifiedName.ToString(e.Name, e.Namespace).Length);
    }

    public static int DetachedNodes(int x)
    {
        var t = new XText(x == 0 ? "hello" : "world!");
        var c = new XComment("old");
        var a = new XText(t);
        var b = new XComment(c);
        t.Value = "now";
        c.Value = a.Value;
        int state = 0;
        try { a.Value = null; }
        catch (ArgumentNullException) { state = 13; }
        try { _ = new XComment((string)null); }
        catch (ArgumentNullException) { state += 31; }
        return unchecked(x + state + a.Value.Length + 3 * b.Value.Length +
            7 * t.Value.Length + 11 * c.Value.Length);
    }

    public static int MemberOptions(int x)
    {
        var xml = new XmlAttributes();
        var soap = new SoapAttributes();
        var a = new XmlReflectionMember();
        var b = new SoapSchemaMember();
        int initial = a.MemberName.Length + b.MemberName.Length;
        xml.Xmlns = x < 0;
        xml.XmlIgnore = x != 0;
        soap.SoapIgnore = x == 0;
        a.MemberName = x < 0 ? null : "id";
        a.IsReturnValue = xml.Xmlns;
        a.OverrideIsNullable = soap.SoapIgnore;
        b.MemberName = a.MemberName;
        return unchecked(x + initial + 3 * b.MemberName.Length + (a.IsReturnValue ? 5 : 7) +
            (a.OverrideIsNullable ? 11 : 13) + (xml.XmlIgnore ? 17 : 19));
    }
}
