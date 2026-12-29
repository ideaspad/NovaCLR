#nullable disable
#pragma warning disable SYSLIB0050, SYSLIB0051 // Direct calls to the inherited legacy serialization contract.
#pragma warning disable CA1416 // The .NET reference runs on Windows.
using System;
using System.ComponentModel;
using System.Net;
using System.Net.Http;
using System.Net.Sockets;
using System.Net.WebSockets;
using System.Runtime.InteropServices;
using System.Runtime.Serialization;
using System.Security.AccessControl;
using System.Security.Principal;
using Microsoft.VisualBasic.FileIO;

public static class ExceptionDetailCases
{
    private static int Hash(string text)
    {
        if (text == null) return -1;
        int value = 17;
        for (int i = 0; i < text.Length; i++) value = unchecked(value * 31 + text[i]);
        return value;
    }

    private static int Native(Win32Exception error, int x)
    {
        if (error.NativeErrorCode != x) return -1;
        ExternalException outer = error;
        return (error.HResult ^ Hash(error.ToString())) + outer.ErrorCode;
    }

    public static int Win32(int x) => Native(new Win32Exception(x, "explicit"), x);

    public static int NullMessage(int x)
    {
        var xml = new System.Xml.XmlException(null, null, x, 7);
        var schema = new System.Xml.Schema.XmlSchemaException(null, null, x, 7);
        return Hash(xml.Message) + Hash(schema.Message)
            + Hash(new Win32Exception(x, null).Message)
            + Hash(new SocketException(x, null).Message)
            + Hash(new WebSocketException(x, (string)null).Message)
            + Hash(new HttpListenerException(x, null).Message);
    }

    public static int Socket(int x)
    {
        var error = new SocketException(x, "socket");
        if ((int)error.SocketErrorCode != x || error.ErrorCode != x) return -1;
        return Native(error, x) + Hash(error.Message);
    }

    public static int Listener(int x)
    {
        var error = new HttpListenerException(x, "listen");
        if (error.ErrorCode != x) return -1;
        return Native(error, x);
    }

    public static int WebSocket(int x)
    {
        var error = new WebSocketException(x, "ws");
        if (error.ErrorCode != x) return -1;
        var info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        error.GetObjectData(info, default);
        if (info.GetInt32("NativeErrorCode") != x) return -2;
        return Native(error, x) + (int)error.WebSocketErrorCode + info.MemberCount;
    }

    public static int HttpIO(int x)
    {
        var cause = new Exception("cause");
        var error = new HttpIOException((HttpRequestError)x, x == 0 ? null : "io", cause);
        if (error.InnerException != cause || (int)error.HttpRequestError != x) return -1;
        return error.HResult + Hash(error.Message);
    }

    public static int HttpProtocol(int x)
    {
        var cause = new Exception("cause");
        long code = ((long)x << 32) | 15;
        var error = new HttpProtocolException(code, x == 0 ? null : "http", cause);
        if (error.InnerException != cause || error.ErrorCode != code) return -1;
        if (error.HttpRequestError != HttpRequestError.HttpProtocolError) return -2;
        return error.HResult + Hash(error.Message);
    }

    public static int Line(int x)
    {
        var cause = new Exception("cause");
        long code = (long)x << 32;
        var error = new MalformedLineException("line", code, cause);
        var simple = new MalformedLineException("line", code);
        if (error.InnerException != cause || error.LineNumber != code || simple.LineNumber != code) return -1;
        return Hash(error.ToString()) ^ Hash(simple.ToString());
    }

    public static int LineDefaults(int x)
    {
        var cause = new Exception("cause");
        var empty = new MalformedLineException();
        var message = new MalformedLineException(x < 0 ? null : "text");
        var wrapped = new MalformedLineException("detail", cause);
        if (wrapped.InnerException != cause || empty.LineNumber != 0) return -1;
        return Hash(empty.Message) + Hash(message.Message) + Hash(wrapped.Message);
    }

    public static int Privilege(int x)
    {
        string name = x < 0 ? null : x == 0 ? "" : "permission";
        var cause = new Exception("cause");
        var a = new PrivilegeNotHeldException();
        var b = new PrivilegeNotHeldException(name);
        var c = new PrivilegeNotHeldException(name, cause);
        if (c.InnerException != cause || b.PrivilegeName != name) return -1;
        var info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        c.GetObjectData(info, default);
        if (info.GetString("PrivilegeName") != name) return -2;
        return Hash(a.Message) + Hash(b.Message) + Hash(c.Message) + info.MemberCount;
    }

    public static int Identity(int x)
    {
        var a = new IdentityNotMappedException();
        var b = new IdentityNotMappedException(x < 0 ? null : "name");
        var c = new IdentityNotMappedException("detail", b);
        var info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        c.GetObjectData(info, default);
        if (c.InnerException != b) return -1;
        return Hash(a.Message) + Hash(b.Message) + Hash(c.Message) + info.MemberCount;
    }

    private sealed class RestoredNative : Win32Exception
    {
        public RestoredNative(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreNative(int x)
    {
        var original = new Win32Exception(x, "message");
        var info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        original.GetObjectData(info, default);
        var copy = new RestoredNative(info, default);
        if (copy.Message != original.Message || copy.HResult != original.HResult) return -1;
        if (copy.NativeErrorCode != info.GetInt32("NativeErrorCode") || copy.NativeErrorCode != x) return -2;
        return info.MemberCount + Hash(copy.Message);
    }

    private sealed class RestoredSocket : SocketException
    {
        public RestoredSocket(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreSocket(int x)
    {
        var original = new SocketException(x, "message");
        var info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        original.GetObjectData(info, default);
        var copy = new RestoredSocket(info, default);
        if (copy.Message != original.Message || copy.HResult != original.HResult) return -1;
        if (copy.NativeErrorCode != info.GetInt32("NativeErrorCode") || copy.NativeErrorCode != x) return -2;
        return info.MemberCount + Hash(copy.Message);
    }

    private sealed class RestoredListener : HttpListenerException
    {
        public RestoredListener(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreListener(int x)
    {
        var original = new HttpListenerException(x, "message");
        var info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        original.GetObjectData(info, default);
        var copy = new RestoredListener(info, default);
        if (copy.Message != original.Message || copy.HResult != original.HResult) return -1;
        if (copy.NativeErrorCode != info.GetInt32("NativeErrorCode") || copy.NativeErrorCode != x) return -2;
        return info.MemberCount + Hash(copy.Message);
    }

    private sealed class RestoredLine : MalformedLineException
    {
        public RestoredLine(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreLine(int x)
    {
        var original = new MalformedLineException("message", (long)x * 10);
        var info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        original.GetObjectData(info, default);
        RestoredLine copy;
        // The .NET 10 reader narrows the serialized Int64 to an Int32.
        try { copy = new RestoredLine(info, default); }
        catch (OverflowException error) { return Hash(error.Message); }
        if (copy.Message != original.Message || copy.HResult != original.HResult) return -1;
        if (copy.LineNumber != info.GetInt64("LineNumber") || copy.LineNumber != original.LineNumber) return -2;
        return info.MemberCount + Hash(copy.Message);
    }
}
