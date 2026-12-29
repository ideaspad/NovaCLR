#nullable disable
using System;
using System.ComponentModel.DataAnnotations;
using System.Data.Common;
using System.Net.Http;
using System.Security.Cryptography;
using System.Text.Json;

public static class Exception27Cases
{
    private static int Hash(string text)
    {
        if (text == null) return -1;
        int hash = 17;
        for (int i = 0; i < text.Length; ++i) hash = hash * 31 + text[i];
        return hash;
    }

    public static int CryptoText(int x)
    {
        string value = x == 0 ? null : x < 0 ? "" : "name";
        var a = new CryptographicException("{{{0,6}}} {0}", value);
        var b = new CryptographicUnexpectedOperationException("left {0,-8}!", value);
        return Hash(a.Message) + Hash(b.Message) * 3 + a.HResult + b.HResult + x;
    }

    public static int InvalidPattern(int x)
    {
        try
        {
            var e = new CryptographicException(x == 0 ? null : x < 0 ? "{" : "{1}", "value");
            return e.HResult;
        }
        catch (ArgumentNullException e) { return Hash(e.ParamName) + x; }
        catch (FormatException e) { return e.HResult + x; }
    }

    public static int Validation(int x)
    {
        var cause = new ValidationException("cause");
        object value = x;
        var e = new ValidationException(x == 0 ? null : "bad", null, value);
        if (e.ValidationAttribute != null || cause.Value != null || e.Value != value) return -1;
        return Hash(e.Message) + (int)e.Value + e.HResult;
    }

    public static int ValidationCatch(int x)
    {
        var e = new ValidationException("invalid", null, x > 0 ? "entry" : null);
        e.Data["state"] = x;
        try { throw e; }
        catch (ValidationException failure)
        {
            return (int)failure.Data["state"] + Hash((string)failure.Value) + Hash(failure.Message);
        }
    }

    private sealed class Provider : DbException
    {
        public Provider(string message, Exception inner) : base(message, inner) { }
    }

    public static int ProviderDefaults(int x)
    {
        try { throw new Provider("failure", new ArgumentException("range")); }
        catch (DbException e)
        {
            if (e.IsTransient || e.BatchCommand != null) return -1;
            return Hash(e.SqlState) + e.ErrorCode + Hash(e.InnerException.Message) + x;
        }
    }

    public static int ExceptionDetails(int x)
    {
        var a = new HttpRequestException("missing", new InvalidOperationException());
        var b = new JsonException(x == 0 ? null : "payload", a);
        if (b.Path != null || b.InnerException != a) return -1;
        return Hash(b.Message) + (int)a.HttpRequestError + a.HResult + x;
    }

    public static int Rethrow(int x)
    {
        var original = new ValidationException("missing", null, x);
        try
        {
            try { throw original; }
            catch (Exception e)
            {
                e.Data["state"] = x + 1;
                throw;
            }
        }
        catch (ValidationException e)
        {
            if (e != original || e.GetBaseException() != e) return -1;
            return (int)e.Value + (int)e.Data["state"] * 3;
        }
    }
}
