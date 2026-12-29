using System;
using System.Xml.Schema;
using System.Xml.Serialization;

public static class Reflection27Cases
{
    public static int Element(int x)
    {
        var a = new XmlElementAttribute();
        var b = new XmlElementAttribute("n");
        var c = new XmlElementAttribute(typeof(int));
        var d = new XmlElementAttribute("d", typeof(string));
        if (x != 0)
        {
            a.ElementName = x < 0 ? null : "e";
            a.Namespace = "urn";
            a.DataType = "date";
            a.IsNullable = true;
            a.Form = XmlSchemaForm.Qualified;
            a.Order = x & 15;
        }
        return x ^ (a.ElementName == "" ? 1 : 0) ^ (a.DataType == "date" ? 2 : 0)
                 ^ (a.Namespace == "urn" ? 4 : 0) ^ (a.IsNullable ? 8 : 0) ^ ((int)a.Form << 4)
                 ^ ((a.Order + 1) << 8) ^ (b.ElementName == "n" ? 8192 : 0)
                 ^ (c.Type == typeof(int) ? 16384 : 0) ^ (d.Type == typeof(string) ? 32768 : 0)
                 ^ (c.ElementName == "" ? 65536 : 0) ^ (d.ElementName == "d" ? 131072 : 0);
    }

    public static int XmlMember(int x)
    {
        var a = new XmlAttributeAttribute();
        var b = new XmlAttributeAttribute("n");
        var c = new XmlAttributeAttribute(typeof(int));
        var d = new XmlAttributeAttribute("d", typeof(string));
        if (x < 0) { a.AttributeName = "a"; a.Namespace = "urn"; a.DataType = "date"; a.Form = XmlSchemaForm.Unqualified; }
        return x ^ (a.AttributeName == "" ? 1 : 0) ^ (a.DataType == "date" ? 2 : 0)
                 ^ (a.Namespace == "urn" ? 4 : 0) ^ ((int)a.Form << 4) ^ (b.AttributeName == "n" ? 64 : 0)
                 ^ (c.Type == typeof(int) ? 128 : 0) ^ (d.Type == typeof(string) ? 256 : 0)
                 ^ (c.AttributeName == "" ? 512 : 0) ^ (d.AttributeName == "d" ? 1024 : 0);
    }

    public static int AnyElement(int x)
    {
        _ = new XmlAnyAttributeAttribute();
        _ = new XmlIgnoreAttribute();
        _ = new XmlNamespaceDeclarationsAttribute();
        var a = new XmlAnyElementAttribute();
        var b = new XmlAnyElementAttribute("b");
        var c = new XmlAnyElementAttribute("c", "urn");
        if (x != 0) { a.Name = "alias"; a.Namespace = "ns"; a.Order = x & 7; }
        return x ^ (a.Name == "alias" ? 1 : 0) ^ (a.Namespace == "ns" ? 2 : 0)
                 ^ (b.Name == "b" ? 4 : 0) ^ (c.Namespace == "urn" ? 8 : 0) ^ (a.Order << 4);
    }

    public static int Root(int x)
    {
        var a = new XmlRootAttribute();
        var b = new XmlRootAttribute("root");
        if (x > 0) { a.ElementName = "x"; a.Namespace = "urn"; a.DataType = "date"; a.IsNullable = false; }
        return x ^ (a.ElementName == "" ? 1 : 0) ^ (a.Namespace == "urn" ? 2 : 0)
                 ^ (a.DataType == "" ? 4 : 0) ^ (a.IsNullable ? 8 : 0) ^ (b.ElementName == "root" ? 16 : 0);
    }

    public static int XmlText(int x)
    {
        var a = new XmlTextAttribute();
        var b = new XmlTextAttribute(typeof(int));
        var c = new XmlEnumAttribute();
        var d = new XmlEnumAttribute("d");
        var e = new XmlSchemaProviderAttribute("Provider") { IsAny = x == 1 };
        if (x != 0) { a.DataType = "string"; c.Name = "c"; }
        return x ^ (a.DataType == "" ? 1 : 0) ^ (b.Type == typeof(int) ? 2 : 0)
                 ^ (c.Name == null ? 4 : 0) ^ (d.Name == "d" ? 8 : 0)
                 ^ (e.MethodName == "Provider" ? 16 : 0) ^ (e.IsAny ? 32 : 0);
    }

    public static int Arrays(int x)
    {
        var a = new XmlArrayAttribute();
        var b = new XmlArrayAttribute("b");
        if (x != 0)
        {
            a.ElementName = "a";
            a.Namespace = "urn";
            a.Form = XmlSchemaForm.Qualified;
            a.IsNullable = x > 0;
            a.Order = x & 63;
        }
        return x ^ (a.ElementName == "" ? 1 : 0) ^ (a.Namespace == "urn" ? 2 : 0)
                 ^ (a.IsNullable ? 4 : 0) ^ (b.ElementName == "b" ? 8 : 0)
                 ^ ((int)a.Form << 4) ^ (a.Order << 6);
    }

    public static int ArrayItems(int x)
    {
        var a = new XmlArrayItemAttribute();
        var b = new XmlArrayItemAttribute("b");
        var c = new XmlArrayItemAttribute(typeof(int));
        var d = new XmlArrayItemAttribute("d", typeof(string));
        if (x != 0)
        {
            a.ElementName = "a";
            a.Namespace = "urn";
            a.DataType = "string";
            a.NestingLevel = x;
            a.Form = XmlSchemaForm.Unqualified;
            a.IsNullable = x > 0;
        }
        return x ^ (a.ElementName == "" ? 1 : 0) ^ (a.Namespace == "urn" ? 2 : 0)
                 ^ (a.DataType == "" ? 4 : 0) ^ (a.IsNullable ? 8 : 0)
                 ^ ((int)a.Form << 4) ^ (b.ElementName == "b" ? 64 : 0)
                 ^ (c.Type == typeof(int) ? 128 : 0) ^ (d.Type == typeof(string) ? 256 : 0)
                 ^ (d.ElementName == "d" ? 512 : 0) ^ (a.NestingLevel << 10);
    }

    public static int Choices(int x)
    {
        var a = new XmlChoiceIdentifierAttribute();
        var b = new XmlChoiceIdentifierAttribute("b");
        var c = new XmlIncludeAttribute(typeof(string));
        var d = new SoapIncludeAttribute(typeof(int));
        if (x > 0) a.MemberName = "a";
        return x ^ (a.MemberName == "" ? 1 : 0) ^ (b.MemberName == "b" ? 2 : 0)
                 ^ (c.Type == typeof(string) ? 4 : 0) ^ (d.Type == typeof(int) ? 8 : 0);
    }

    public static int Assembly(int x)
    {
        var a = new XmlSerializerAssemblyAttribute();
        var b = new XmlSerializerAssemblyAttribute("b");
        var c = new XmlSerializerAssemblyAttribute("c", "file");
        if (x < 0) { a.AssemblyName = "a"; a.CodeBase = "source"; }
        return x ^ (a.AssemblyName == null ? 1 : 0) ^ (a.CodeBase == "source" ? 2 : 0)
                 ^ (b.AssemblyName == "b" ? 4 : 0) ^ (c.CodeBase == "file" ? 8 : 0);
    }

    public static int Version(int x)
    {
        var a = new XmlSerializerVersionAttribute();
        var b = new XmlSerializerVersionAttribute(typeof(int));
        if (x > 0) { a.Namespace = "ns"; a.ParentAssemblyId = "parent"; a.Version = "1"; }
        return x ^ (a.Namespace == null ? 1 : 0) ^ (a.ParentAssemblyId == "parent" ? 2 : 0)
                 ^ (a.Version == "1" ? 4 : 0) ^ (b.Type == typeof(int) ? 8 : 0);
    }

    public static int Types(int x)
    {
        var a = new XmlTypeAttribute();
        var b = new XmlTypeAttribute("b");
        if (x != 0) { a.Namespace = "ns"; a.TypeName = "item"; a.AnonymousType = true; a.IncludeInSchema = x < 0; }
        return x ^ (a.Namespace == "ns" ? 1 : 0) ^ (a.TypeName == "" ? 2 : 0)
                 ^ (a.AnonymousType ? 4 : 0) ^ (a.IncludeInSchema ? 8 : 0) ^ (b.TypeName == "b" ? 16 : 0);
    }

    public static int SoapNames(int x)
    {
        _ = new SoapIgnoreAttribute();
        var a = new SoapAttributeAttribute();
        var b = new SoapAttributeAttribute("b");
        var c = new SoapElementAttribute();
        var d = new SoapElementAttribute("d");
        if (x != 0)
        {
            a.AttributeName = "a"; a.Namespace = "urn"; a.DataType = "date";
            c.ElementName = "c"; c.DataType = "string"; c.IsNullable = x < 0;
        }
        return x ^ (a.AttributeName == "" ? 1 : 0) ^ (a.DataType == "date" ? 2 : 0)
                 ^ (a.Namespace == "urn" ? 4 : 0) ^ (b.AttributeName == "b" ? 8 : 0)
                 ^ (c.ElementName == "" ? 16 : 0) ^ (c.DataType == "string" ? 32 : 0)
                 ^ (c.IsNullable ? 64 : 0) ^ (d.ElementName == "d" ? 128 : 0);
    }

    public static int SoapTypes(int x)
    {
        var a = new SoapTypeAttribute();
        var b = new SoapTypeAttribute("b");
        var c = new SoapTypeAttribute("c", "urn");
        var d = new SoapEnumAttribute();
        var e = new SoapEnumAttribute("e");
        if (x < 0) { a.TypeName = "item"; a.IncludeInSchema = false; a.Namespace = "ns"; d.Name = "d"; }
        return x ^ (a.TypeName == "" ? 1 : 0) ^ (a.IncludeInSchema ? 2 : 0)
                 ^ (a.Namespace == "ns" ? 4 : 0) ^ (b.TypeName == "b" ? 8 : 0)
                 ^ (c.Namespace == "urn" ? 16 : 0) ^ (d.Name == "" ? 32 : 0) ^ (e.Name == "e" ? 64 : 0);
    }

    public static int TypeArguments(int x)
    {
        var a = new XmlAttributeAttribute();
        var b = new XmlElementAttribute();
        var c = new XmlTextAttribute();
        var d = new XmlArrayItemAttribute();
        var e = new XmlSerializerVersionAttribute();
        var f = new XmlIncludeAttribute(typeof(int));
        var g = new SoapIncludeAttribute(typeof(string));
        Type type = x < 0 ? typeof(int) : x == 0 ? null : typeof(string);
        a.Type = type;
        b.Type = type;
        c.Type = type;
        d.Type = type;
        e.Type = type;
        f.Type = type;
        g.Type = type;
        return x ^ (a.Type == typeof(int) ? 1 : 0) ^ (b.Type == null ? 2 : 0)
                 ^ (c.Type == typeof(string) ? 4 : 0) ^ (d.Type == typeof(int) ? 8 : 0)
                 ^ (e.Type == null ? 16 : 0) ^ (f.Type == typeof(string) ? 32 : 0)
                 ^ (g.Type == typeof(int) ? 64 : 0);
    }

    public static int XmlElementOrder(int x)
    {
        var a = new XmlElementAttribute { Order = 5 };
        try { a.Order = x; }
        catch (ArgumentException) { return x ^ a.Order; }
        return x ^ (a.Order << 1);
    }

    public static int XmlArrayOrder(int x)
    {
        var a = new XmlArrayAttribute { Order = 5 };
        try { a.Order = x; }
        catch (ArgumentException) { return x ^ a.Order; }
        return x ^ (a.Order << 1);
    }

    public static int XmlAnyElementOrder(int x)
    {
        var a = new XmlAnyElementAttribute { Order = 5 };
        try { a.Order = x; }
        catch (ArgumentException) { return x ^ a.Order; }
        return x ^ (a.Order << 1);
    }
}
