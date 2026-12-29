#nullable disable
#pragma warning disable SYSLIB0050, SYSLIB0051 // Deliberate verification of the legacy serializer.
using System;
using System.ComponentModel;
using System.Net;
using System.Net.NetworkInformation;
using System.Net.Sockets;
using System.Runtime.Serialization;

public static class Exceptions31Cases
{
    private sealed class RestoredSocket : SocketException
    {
        public RestoredSocket(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public int Code() => base.ErrorCode;
        public string Detail() => base.Message;
    }

    private sealed class RestoredListener : HttpListenerException
    {
        public RestoredListener(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public int Code() => base.ErrorCode;
    }

    private sealed class RestoredNetwork : NetworkInformationException
    {
        public RestoredNetwork(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public int Code() => base.ErrorCode;
    }

    private sealed class RestoredLicense : LicenseException
    {
        public RestoredLicense(SerializationInfo info, StreamingContext context) : base(info, context) { }
        public void Save(SerializationInfo info) => base.GetObjectData(info, default);
    }

    public static int Socket(int x)
    {
        string text = x > 0 ? "retry" : "socket";
        var info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        new SocketException(x, text).GetObjectData(info, default);
        var copy = new RestoredSocket(info, default);
        if (copy.Detail() != text || copy.NativeErrorCode != copy.Code()) return -1;
        return copy.Code() ^ copy.Detail().Length;
    }

    public static int Listener(int x)
    {
        var info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        new HttpListenerException(x, "listen").GetObjectData(info, default);
        var copy = new RestoredListener(info, default);
        return copy.Code() + copy.Message.Length;
    }

    public static int Network(int x)
    {
        var info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        new NetworkInformationException(x).GetObjectData(info, default);
        var copy = new RestoredNetwork(info, default);
        return copy.Code() + copy.NativeErrorCode * 3;
    }

    public static int License(int x)
    {
        var type = TypedReference.GetTargetType(__makeref(x));
        var original = new LicenseException(type, null, "denied", new Exception("cause"));
        var saved = new SerializationInfo(type, new FormatterConverter());
        original.GetObjectData(saved, default);
        var copy = new RestoredLicense(saved, default);
        var info = new SerializationInfo(type, new FormatterConverter());
        copy.Save(info);
        return info.MemberCount + info.GetInt32("HResult") + info.GetString("Message").Length * 3 + x;
    }
}

