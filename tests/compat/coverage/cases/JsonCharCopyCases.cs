using System;
using System.Text.Json;

public static class JsonCharCopyCases
{
    public static int Text(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "\"雪🦉\""u8 : "\"a/b\""u8);
        reader.Read();
        char[] dest = new char[5];
        dest[0] = '?';
        dest[4] = '!';
        int n = reader.CopyString(dest.AsSpan(1, 3));
        return unchecked(n * 31 + dest[0] + dest[1] * 313 + dest[2] * 317 + dest[3] + dest[4]);
    }

    public static int Escapes(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "\"\\u96ea\\uD83E\\uDD89\""u8 : "\"a\\/\\n\""u8);
        reader.Read();
        char[] dest = new char[3];
        int n = reader.CopyString(dest);
        return unchecked(n * 31 + dest[0] * 313 + dest[1] * 317 + dest[2]);
    }

    public static int Property(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "{\"\\u96ea\":2}"u8 : "{\"雪\":2}"u8);
        reader.Read();
        reader.Read();
        char[] dest = new char[2];
        dest[1] = '!';
        int n = reader.CopyString(dest);
        return n * 100000 + dest[0] + dest[1];
    }

    public static int WrongToken(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "[]"u8 : x == 1 ? "null"u8 :
            x == -1 ? "{}"u8 : x < 0 ? "18"u8 : "true"u8);
        reader.Read();
        char[] dest = new char[2];
        dest[0] = '*';
        try { return reader.CopyString(dest); }
        catch (InvalidOperationException e)
        {
            int hash = e.Source == "System.Text.Json.Rethrowable" ? dest[0] : 0;
            var message = e.Message;
            for (int i = 0; i < message.Length; ++i) hash = unchecked(hash * 31 + message[i]);
            return hash;
        }
    }

    public static int InvalidSurrogate(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "\"a\\uDFFF\""u8 : "\"\\uD800\""u8);
        reader.Read();
        char[] dest = new char[4];
        dest[0] = '*';
        try { return reader.CopyString(dest); }
        catch (InvalidOperationException) { return -dest[0] - (int)reader.BytesConsumed; }
    }

    public static int ResumeBeforeRead(int x)
    {
        var first = new Utf8JsonReader(x < 0 ? "[\"雪\""u8 : "[\"abc\""u8, false, default);
        first.Read();
        first.Read();
        var next = new Utf8JsonReader(",true]"u8, true, first.CurrentState);
        char[] dest = new char[3];
        dest[0] = '!';
        return next.CopyString(dest) * 100000 + dest[0];
    }

    public static int ShortCopy(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "\"\\u96ea\\uD83E\\uDD89\""u8 : "\"abc\""u8);
        reader.Read();
        char[] dest = new char[4];
        dest[0] = '?';
        dest[1] = '1';
        dest[2] = '2';
        dest[3] = '!';
        try { return reader.CopyString(dest.AsSpan(1, 2)); }
        catch (ArgumentException e)
        {
            return (e.ParamName == "chars" ? 100000 : 0) + dest[0] + dest[1] * 100 + dest[2] + dest[3];
        }
    }

    public static int Recovery(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "[\"\\u96ea\\uD83E\\uDD89\",\"\"]"u8 : "[\"a\\/\\n\",\"a\"]"u8);
        if (!reader.Read() || !reader.Read()) return -1;
        char[] small = new char[4];
        small[0] = '?';
        small[1] = 'x';
        small[2] = 'y';
        small[3] = '!';
        int acc = 0;
        try { return reader.CopyString(small.AsSpan(1, 2)); }
        catch (ArgumentException e)
        {
            acc = (e.ParamName == "chars" ? 10000 : 0) + small[0] + small[1] * 100 + small[2] + small[3] +
                (int)reader.TokenStartIndex * 7 + (int)reader.BytesConsumed * 13;
        }
        char[] full = new char[3];
        int copied = reader.CopyString(full);
        if (!reader.Read()) return -2;
        int emptyRes = 0;
        try { emptyRes = reader.CopyString(Span<char>.Empty) + 50; }
        catch (ArgumentException e) { emptyRes = e.ParamName == "chars" ? -77 : -1; }
        return unchecked(acc * 31 + copied * 17 + full[0] + full[1] * 3 + full[2] * 5 + emptyRes);
    }

    public static int StaleEscaped(int x)
    {
        var first = new Utf8JsonReader(x < 0 ? "[\"\\u96ea\""u8 : "[\"a\\tb\""u8, false, default);
        first.Read();
        first.Read();
        var next = new Utf8JsonReader(",true]"u8, true, first.CurrentState);
        char[] dest = new char[3];
        dest[0] = '!';
        try { return next.CopyString(dest); }
        catch (ArgumentOutOfRangeException) { return -200 + dest[0]; }
    }
}
