#nullable disable
#pragma warning disable SYSLIB0050, SYSLIB0051 // Verify direct calls to legacy serializers.
using System;
using System.Runtime.Serialization;

// Explicit base calls exercise overrides without virtual dispatch to Exception.
public static class Exceptions29Cases
{
    private static int Hash(string text)
    {
        if (text == null) return -1;
        int result = 17;
        for (int i = 0; i < text.Length; i++) result = 31 * result + text[i];
        return result;
    }

    private static string Text(int x) => x == 0 ? "" : x > 0 ? "detail" : "unavailable";

    private sealed class Provider : System.Data.Common.DbException
    {
        public Provider(string message) : base(message) { }
        public bool Empty() => base.DbBatchCommand == null;
    }

    public static int Database(int x)
    {
        var e = new Provider(Text(x));
        return (e.Empty() ? Hash(e.Message) : -1) + x;
    }

    private sealed class Validation : System.Xml.Schema.XmlSchemaValidationException
    {
        public Validation(string message) : base(message) { }
        public void Set(object value) => base.SetSourceObject(value);
    }

    public static int Source(int x)
    {
        var e = new Validation(Text(x));
        var other = new Validation(Text(x));
        object value = x;
        e.Set(value);
        GC.Collect();
        if (e.SourceObject != value || other.SourceObject != null) return -1;
        int result = (int)e.SourceObject;
        e.Set(e.Message);
        result += Hash((string)e.SourceObject);
        e.Set(null);
        return e.SourceObject == null ? result : -2;
    }

    private sealed class LocalCultureNotFound : System.Globalization.CultureNotFoundException
    {
        public LocalCultureNotFound(string message) : base(message) { }
        public string Read() => base.Message;
    }

    public static int CultureNotFound(int x)
    {
        var e = new LocalCultureNotFound(Text(x));
        return x + e.HResult + Hash(e.Read());
    }

    private sealed class LocalFileLoad : System.IO.FileLoadException
    {
        public LocalFileLoad(string message) : base(message) { }
        public string Read() => base.Message;
        public string Describe() => base.ToString();
    }

    public static int FileLoad(int x)
    {
        var e = new LocalFileLoad(Text(x));
        return x + e.HResult + Hash(e.Read()) + Hash(e.Describe()) * 3;
    }

    private sealed class LocalFileNotFound : System.IO.FileNotFoundException
    {
        public LocalFileNotFound(string message) : base(message) { }
        public string Read() => base.Message;
        public string Describe() => base.ToString();
    }

    public static int FileNotFound(int x)
    {
        var e = new LocalFileNotFound(Text(x));
        return x + e.HResult + Hash(e.Read()) + Hash(e.Describe()) * 3;
    }

    private sealed class LocalJson : System.Text.Json.JsonException
    {
        public LocalJson(string message) : base(message) { }
        public string Read() => base.Message;
    }

    public static int Json(int x)
    {
        var e = new LocalJson(Text(x));
        return x + e.HResult + Hash(e.Read());
    }

    private sealed class LocalXml : System.Xml.XmlException
    {
        public LocalXml(string message) : base(message) { }
        public string Read() => base.Message;
    }

    public static int Xml(int x)
    {
        var e = new LocalXml(Text(x));
        return x + e.HResult + Hash(e.Read());
    }

    private sealed class LocalXmlSchema : System.Xml.Schema.XmlSchemaException
    {
        public LocalXmlSchema(string message) : base(message) { }
        public string Read() => base.Message;
    }

    public static int XmlSchema(int x)
    {
        var e = new LocalXmlSchema(Text(x));
        return x + e.HResult + Hash(e.Read());
    }

    private sealed class LocalXPath : System.Xml.XPath.XPathException
    {
        public LocalXPath(string message) : base(message) { }
        public string Read() => base.Message;
    }

    public static int XPath(int x)
    {
        var e = new LocalXPath(Text(x));
        return x + e.HResult + Hash(e.Read());
    }

    private sealed class LocalXslt : System.Xml.Xsl.XsltException
    {
        public LocalXslt(string message) : base(message) { }
        public string Read() => base.Message;
    }

    public static int Xslt(int x)
    {
        var e = new LocalXslt(Text(x));
        return x + e.HResult + Hash(e.Read());
    }

    private sealed class LocalExternal : System.Runtime.InteropServices.ExternalException
    {
        public LocalExternal(string message) : base(message) { }
        public string Describe() => base.ToString();
    }

    public static int External(int x)
    {
        var e = new LocalExternal(Text(x));
        return x + e.HResult + Hash(e.Describe()) * 3;
    }

    private sealed class LocalCOM : System.Runtime.InteropServices.COMException
    {
        public LocalCOM(string message) : base(message) { }
        public string Describe() => base.ToString();
    }

    public static int COM(int x)
    {
        var e = new LocalCOM(Text(x));
        return x + e.HResult + Hash(e.Describe()) * 3;
    }

    private sealed class LocalSecurity : System.Security.SecurityException
    {
        public LocalSecurity(string message) : base(message) { }
        public string Describe() => base.ToString();
    }

    public static int Security(int x)
    {
        var e = new LocalSecurity(Text(x));
        return x + e.HResult + Hash(e.Describe()) * 3;
    }

    private sealed class LocalMalformedLine : Microsoft.VisualBasic.FileIO.MalformedLineException
    {
        public LocalMalformedLine(string message) : base(message) { }
        public string Describe() => base.ToString();
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int MalformedLine(int x)
    {
        var e = new LocalMalformedLine(Text(x));
        var info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        e.Save(info);
        return x + e.HResult + Hash(e.Describe()) * 3 + info.MemberCount * 7;
    }

    private sealed class LocalWin32 : System.ComponentModel.Win32Exception
    {
        public LocalWin32(string message) : base(message) { }
        public string Describe() => base.ToString();
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int Win32(int x)
    {
        var e = new LocalWin32(Text(x));
        var info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        e.Save(info);
        return x + e.HResult + Hash(e.Describe()) * 3 + info.MemberCount * 7;
    }

    // Normalize only the CR in CRLF so both hosts exercise the same fields.
    private static int FileText(Exception e)
    {
        string text = e.ToString();
        int hash = 17;
        for (int i = 0; i < text.Length; ++i)
            if (text[i] != '\r') hash = hash * 31 + text[i];
        return hash;
    }

    public static int FileDetail(int x)
    {
        string file = x > 0 ? "name.dll" : x < 0 ? "" : null;
        var cause = new Exception(Text(x));
        var load = new System.IO.FileLoadException(Text(x), file, cause);
        var missing = new System.IO.FileNotFoundException(Text(x), file, cause);
        return FileText(load) + FileText(missing) * 7 + x;
    }
}
