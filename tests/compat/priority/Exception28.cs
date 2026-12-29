#nullable disable
#pragma warning disable SYSLIB0050, SYSLIB0051 // Exercise legacy serialization directly.
using System;
using System.Data;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Runtime.Serialization;
using System.Xml.Xsl;

public static class Exception28Cases
{
    private static int Hash(string value)
    {
        if (value == null) return -1;
        int hash = 17;
        for (int i = 0; i < value.Length; ++i) hash = hash * 31 + value[i];
        return hash;
    }

    public static int Compile(int x)
    {
        var cause = new Exception("cause");
        string uri = x < 0 ? null : "urn:sheet";
        try { throw new XsltCompileException(cause, uri, x, x + 2); }
        catch (XsltException e)
        {
            if (e.InnerException != cause) return -1;
            return Hash(e.Message) + Hash(e.SourceUri) * 5 + e.LineNumber * 3 + e.LinePosition + e.HResult;
        }
    }

    public static int ReflectionEmpty(int x)
    {
        var a = new ReflectionTypeLoadException(null, null);
        var b = new ReflectionTypeLoadException(null, null, x > 0 ? "" : null);
        if (a.Types != b.Types || a.LoaderExceptions != b.LoaderExceptions) return -1;
        return Hash(a.Message) + a.Types.Length + b.LoaderExceptions.Length + Hash(b.Message) * 3 + x;
    }

    public static int ReflectionChildren(int x)
    {
        var a = new Exception("inner");
        var children = new Exception[] { null, a, new DivideByZeroException("tail") };
        var error = new ReflectionTypeLoadException(null, children, x > 0 ? "loader" : null);
        if (error.LoaderExceptions != children || error.LoaderExceptions[1] != a) return -1;
        int original = Hash(error.Message);
        children[1] = null;
        return original + Hash(error.Message) * 3 + Hash(error.ToString()) * 5 + x;
    }

    public static int ReflectionCatch(int x)
    {
        var children = new Exception[] { new Exception("first"), null };
        try { throw new ReflectionTypeLoadException(null, children); }
        catch (ReflectionTypeLoadException e)
        {
            var info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
            e.GetObjectData(info, default);
            return Hash(e.Message) + e.HResult + e.LoaderExceptions.Length + info.MemberCount + x;
        }
    }

    public static int Concurrency(int x)
    {
        var cause = new Exception("cause");
        var a = new DBConcurrencyException("conflict", cause, null);
        if (a.InnerException != cause || a.Row != null || a.RowCount != 0) return -1;
        a.CopyToRows(null);
        a.CopyToRows(null, x);
        a.Row = null;
        return Hash(a.Message) + a.RowCount + a.HResult + x;
    }

    public static int ConcurrencyCatch(int x)
    {
        var error = new DBConcurrencyException("changed");
        error.Row = null;
        try { throw error; }
        catch (DBConcurrencyException e)
        {
            return e.RowCount * 7 + Hash(e.Message) + (e.Row == null ? x : -1);
        }
    }

    public static int Interop(int x)
    {
        var a = new ExternalException("external", x);
        var b = new COMException(x == 0 ? "" : "com", x);
        return Hash(a.ToString()) + Hash(b.ToString()) * 7;
    }
}
