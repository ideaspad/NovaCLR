using System;
using System.Net;
using System.Net.Mail;
using System.Net.WebSockets;
using System.Runtime.Serialization;
using System.Text;

public static class Exception24Cases
{
    private static int Hash(string s)
    {
        if (s == null) return -1;
        var hash = 17;
        for (var i = 0; i < s.Length; i++) hash = unchecked(hash * 31 + s[i]);
        return hash;
    }

    public static int DecoderBytes(int x)
    {
        var bytes = new byte[2];
        var error = new DecoderFallbackException(x == 0 ? null : "decode", bytes, x);
        bytes[1] = (byte)(x + 3);
        return error.Index + error.BytesUnknown[1] + Hash(error.Message) + error.HResult;
    }

    public static int DecoderDefaults(int x)
    {
        var error = new DecoderFallbackException("decode", null, x);
        var other = new DecoderFallbackException();
        return error.Index + other.Index + (error.BytesUnknown == null && other.BytesUnknown == null ? 17 : 2);
    }

    public static int EncoderDefaults(int x)
    {
        var error = new EncoderFallbackException("encode", new Exception("cause"));
        return error.Index + error.CharUnknown + error.CharUnknownHigh + error.CharUnknownLow
            + (error.IsUnknownSurrogate() ? -1 : x) + Hash(error.InnerException.Message);
    }

    public static int SmtpDefaults(int x)
    {
        var error = new SmtpException((SmtpStatusCode)x);
        var login = new SmtpException(SmtpStatusCode.MustIssueStartTlsFirst);
        return Hash(error.Message) + (int)error.StatusCode + Hash(login.Message)
            + (int)new SmtpException().StatusCode + (int)new SmtpException("smtp").StatusCode;
    }

    public static int SmtpChange(int x)
    {
        var error = new SmtpException((SmtpStatusCode)x, x == 0 ? null : "smtp");
        var initial = (int)error.StatusCode;
        error.StatusCode = (SmtpStatusCode)(x + 2);
        return initial + 7 * (int)error.StatusCode + Hash(error.Message);
    }

#pragma warning disable SYSLIB0050, SYSLIB0051
    public static int SmtpSnapshot(int x)
    {
        var error = new SmtpException((SmtpStatusCode)x);
        var info = new SerializationInfo(TypedReference.GetTargetType(__makeref(x)), new FormatterConverter());
        error.GetObjectData(info, default);
        error.StatusCode = SmtpStatusCode.Ok;
        return info.GetInt32("Status") + (int)error.StatusCode + info.MemberCount;
    }
#pragma warning restore SYSLIB0050, SYSLIB0051

    public static int Recipient(int x)
    {
        var error = new SmtpFailedRecipientException((SmtpStatusCode)x, "address");
        var server = new SmtpFailedRecipientException(SmtpStatusCode.MailboxBusy, "to", x == 0 ? null : "busy");
        return Hash(error.Message) + Hash(error.FailedRecipient) + (int)error.StatusCode
            + Hash(server.Message) + Hash(server.FailedRecipient) + (int)server.StatusCode;
    }

    public static int WebStatus(int x)
    {
        var error = new WebException(x == 0 ? null : "web", (WebExceptionStatus)x);
        return Hash(error.Message) + error.HResult + (int)error.Status
            + (int)new WebException().Status + (int)new WebException("web", new Exception()).Status;
    }

    public static int WebCause(int x)
    {
        var cause = new ArgumentException("why");
        var error = new WebException("failed", cause, (WebExceptionStatus)x, null);
        return error.HResult + (int)error.Status + Hash(error.InnerException.Message)
            + (error.Response == null ? 7 : 3);
    }

    private static int Socket(WebSocketException e)
    {
        return Hash(e.Message) + e.HResult + e.NativeErrorCode + e.ErrorCode
            + (int)e.WebSocketErrorCode * 7 + (e.InnerException == null ? 0 : Hash(e.InnerException.Message));
    }

    public static int SocketText(int x)
    {
        var cause = new ArgumentException("cause");
        return Socket(new WebSocketException("text")) + Socket(new WebSocketException("other", cause))
            + Socket(new WebSocketException(x, cause));
    }

    public static int SocketKind(int x)
    {
        var cause = new ArgumentException("cause");
        return Socket(new WebSocketException((WebSocketError)x))
            + Socket(new WebSocketException((WebSocketError)x, cause))
            + Socket(new WebSocketException((WebSocketError)x, x == 0 ? null : "text"))
            + Socket(new WebSocketException((WebSocketError)x, "other", cause));
    }

    public static int SocketNative(int x)
    {
        var cause = new ArgumentException("cause");
        return Socket(new WebSocketException(WebSocketError.InvalidState, x))
            + Socket(new WebSocketException(WebSocketError.InvalidState, x, cause))
            + Socket(new WebSocketException(WebSocketError.InvalidState, x, x == 0 ? null : "text"))
            + Socket(new WebSocketException((WebSocketError)x, -4, "other", cause));
    }
}

