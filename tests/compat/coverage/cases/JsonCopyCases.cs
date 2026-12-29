using System;
using System.Text.Json;

public static class JsonCopyCases
{
    public static int ManagedCopy(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "\"\""u8 : x == 1 ? "\"雪\""u8 : x == -1 ? "\"A\\nB\""u8 :
            x < 0 ? "\"\\u96ea\""u8 : "\"\\ud83d\\ude80\""u8);
        reader.Read();
        byte[] bytes = new byte[6];
        bytes[0] = 17;
        bytes[5] = 23;
        int n = reader.CopyString(bytes.AsSpan(1, 4));
        int hash = n;
        for (int i = 0; i < bytes.Length; ++i) hash = unchecked(hash * 31 + bytes[i]);
        return hash;
    }

    public static int StackCopy(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "\"\\u96ea\""u8 : "\"abc\""u8);
        reader.Read();
        Span<byte> dest = stackalloc byte[5];
        dest[0] = 17;
        dest[4] = 23;
        int n = reader.CopyString(dest.Slice(1, 3));
        for (int i = 0; i < dest.Length; ++i) n = unchecked(n * 31 + dest[i]);
        return n;
    }

    public static int WrongToken(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "null"u8 : x == 1 ? "true"u8 :
            x == -1 ? "false"u8 : x < 0 ? "-42.5"u8 : "[]"u8);
        reader.Read();
        byte[] dest = new byte[4];
        dest[0] = 42;
        try
        {
            return reader.CopyString(dest);
        }
        catch (InvalidOperationException e)
        {
            int hash = e.Source == "System.Text.Json.Rethrowable" ? dest[0] : 0;
            string message = e.Message;
            for (int i = 0; i < message.Length; ++i) hash = unchecked(hash * 31 + message[i]);
            return hash;
        }
    }

    public static int ResumeProperty(int x)
    {
        var first = new Utf8JsonReader(x < 0 ? "{ \"ke\\u"u8 : "{ \"ke\\u0079\""u8, false, default);
        if (!first.Read() || first.Read()) return -1;
        var second = new Utf8JsonReader("\"ke\\u0079\":true}"u8, true, first.CurrentState);
        if (!second.Read()) return -2;
        var dest = new byte[4];
        int written = second.CopyString(dest);
        return (int)second.BytesConsumed * 1000 + written * 100 + dest[2];
    }

    public static int ResumeBeforeRead(int x)
    {
        var first = new Utf8JsonReader(x < 0 ? "[\"snow\""u8 : "[\"abc\""u8, false, default);
        first.Read();
        first.Read();
        var next = new Utf8JsonReader(",true]"u8, true, first.CurrentState);
        byte[] dest = new byte[6];
        dest[0] = 19;
        return next.CopyString(dest) * 100 + dest[0];
    }

    public static int ShortCopy(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "\"abc\""u8 : "\"雪\""u8);
        reader.Read();
        byte[] dest = new byte[2];
        dest[0] = 23;
        dest[1] = 37;
        try { return reader.CopyString(dest); }
        catch (ArgumentException e)
        {
            return (e.ParamName == "destination" ? 10000 : 0) + dest[0] * 100 + dest[1];
        }
    }

    // Keep both unsupported store states in the oracle. A previous escaped
    // token must not be copied, and a partial decode must not report success.
    public static int StaleEscaped(int x)
    {
        var first = new Utf8JsonReader(x < 0 ? "[\"pre\\n\""u8 : "[\"\\u96ea\""u8, false, default);
        first.Read();
        first.Read();
        var next = new Utf8JsonReader(",true]"u8, true, first.CurrentState);
        byte[] dest = new byte[6];
        dest[0] = 19;
        try { return next.CopyString(dest); }
        catch (ArgumentOutOfRangeException) { return -200 + dest[0]; }
    }

    public static int ShortEscaped(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "\"a\\nb\""u8 : "\"\\u96ea\""u8);
        reader.Read();
        byte[] dest = new byte[2];
        dest[0] = 23;
        dest[1] = 37;
        try { return reader.CopyString(dest); }
        catch (ArgumentException e)
        {
            return (e.ParamName == "destination" ? 10000 : 0) + dest[0] * 100 + dest[1];
        }
    }
}
