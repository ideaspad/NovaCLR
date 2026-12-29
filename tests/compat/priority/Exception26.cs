#nullable disable
#pragma warning disable SYSLIB0050, SYSLIB0051 // Direct calls to the legacy .NET serialization surface.
using System;
using System.ComponentModel;
using System.Data.Common;
using System.Net;
using System.Net.NetworkInformation;
using System.Net.Sockets;
using System.Net.WebSockets;
using System.Runtime.InteropServices;
using System.Runtime.Serialization;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;

public static class Exception26Cases
{
    private static int Hash(string text)
    {
        if (text == null) return -1;
        int hash = 17;
        for (int i = 0; i < text.Length; ++i) hash = hash * 31 + text[i];
        return hash;
    }

    private static int Native(Win32Exception error)
    {
        // Native error text is localized. Compare its presence, not its language.
        if (error.Message == null || error.Message.Length == 0) return 1;
        ExternalException outer = error;
        return error.HResult * 11 + error.NativeErrorCode * 5 + outer.ErrorCode;
    }

    public static int NativeDefault(int x)
    {
        var a = new Win32Exception();
        var b = new HttpListenerException();
        var c = new WebSocketException();
        var d = new NetworkInformationException();
        var e = new SocketException();
        if (a.InnerException != null || c.InnerException != null) return -1;
        return a.HResult + b.HResult + c.HResult + d.HResult + e.HResult + x;
    }

    public static int NativeCodes(int x)
    {
        var a = new Win32Exception(x);
        var b = new HttpListenerException(x);
        var c = new NetworkInformationException(x);
        return Native(a) + Native(b) * 3 + Native(c) * 5;
    }

    public static int NativeSockets(int x)
    {
        var a = new SocketException(x);
        var b = new WebSocketException(x);
        return Native(a) + (int)a.SocketErrorCode + Native(b) * 7 + (int)b.WebSocketErrorCode;
    }

    public static int NativeText(int x)
    {
        string text = x == 0 ? null : x > 0 ? "reason" : "";
        var a = new Win32Exception(text);
        try { throw new Win32Exception(text, a); }
        catch (ExternalException e)
        {
            return Hash(e.Message) * 5 + Hash(a.Message) + e.HResult + (e.InnerException == a ? x : -1);
        }
    }

    private sealed class NetworkCopy : NetworkInformationException
    {
        public NetworkCopy(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreNetwork(int x)
    {
        var info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        var a = new NetworkInformationException(x);
        a.GetObjectData(info, default);
        var b = new NetworkCopy(info, default);
        if (b.Message != a.Message || b.NativeErrorCode != x) return -1;
        return info.GetInt32("NativeErrorCode") + info.MemberCount + b.ErrorCode + b.HResult;
    }

    private sealed class LicenseCopy : LicenseException
    {
        public LicenseCopy(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int RestoreLicense(int x)
    {
        var type = TypedReference.GetTargetType(__makeref(x));
        var info = new SerializationInfo(type, new FormatterConverter());
        var original = new LicenseException(type, null, "not licensed", new Exception("reason"));
        original.GetObjectData(info, default);
        var copy = new LicenseCopy(info, default);
        // The legacy .NET 10 deserializer does not restore the Type field.
        if ((object)copy.LicensedType != null || copy.InnerException != original.InnerException) return -1;
        return Hash(copy.Message) + info.MemberCount + info.GetInt32("HResult") + x;
    }

    private sealed class ProviderError : DbException
    {
        public ProviderError() { }
        public ProviderError(string message) : base(message) { }
        public ProviderError(string message, Exception inner) : base(message, inner) { }
        public ProviderError(SerializationInfo info, StreamingContext context) : base(info, context) { }
    }

    public static int Database(int x)
    {
        var a = new ProviderError();
        var b = new ProviderError(x == 0 ? null : "query");
        try { throw new ProviderError("provider", b); }
        catch (DbException e)
        {
            return Hash(a.Message) + Hash(b.Message) + Hash(e.Message) + e.ErrorCode + (e.InnerException == b ? 1 : 2);
        }
    }

    public static int RestoreDatabase(int x)
    {
        var info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        var original = new ProviderError("database");
        original.GetObjectData(info, default);
        var copy = new ProviderError(info, default);
        return Hash(copy.Message) + info.MemberCount + copy.HResult + x;
    }

    public static int ErrorCode(int x)
    {
        try { throw new CryptographicException(x); }
        catch (CryptographicException e) { return e.HResult + Hash(e.Message); }
    }

    public static int LoadLimit(int x)
    {
        try { throw new Pkcs12LoadLimitExceededException(x == 0 ? null : x < 0 ? "" : "size"); }
        catch (CryptographicException e) { return e.HResult + Hash(e.Message) + x; }
    }
}
