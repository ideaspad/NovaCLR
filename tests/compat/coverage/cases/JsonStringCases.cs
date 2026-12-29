using System;
using System.Text.Json;

public static class JsonStringCases
{
    public static int Text(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "\"雪🦉\""u8 : "\"a/b\""u8);
        reader.Read();
        var text = reader.GetString();
        return unchecked(text.Length * 31 + text[0] * 313 + text[1] * 317 + text[2]);
    }

    public static int Escapes(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "\"\\u96ea\\uD83E\\uDD89\""u8 : "\"a\\/\\n\""u8);
        reader.Read();
        var text = reader.GetString();
        return unchecked(text.Length * 31 + text[0] * 313 + text[1] * 317 + text[2]);
    }

    public static int NullOrEmpty(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "null"u8 : "\"\""u8);
        reader.Read();
        var text = reader.GetString();
        return text == null ? -1 : text.Length;
    }

    public static int Property(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "{\"\\u96ea\":2}"u8 : "{\"雪\":2}"u8);
        reader.Read();
        reader.Read();
        var property = reader.GetString();
        reader.Read();
        return property[0] + (int)reader.BytesConsumed;
    }

    public static int WrongToken(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "[]"u8 : x == 1 ? "false"u8 :
            x == -1 ? "{}"u8 : x < 0 ? "18"u8 : "true"u8);
        reader.Read();
        try { return reader.GetString().Length; }
        catch (InvalidOperationException e)
        {
            int hash = e.Source == "System.Text.Json.Rethrowable" ? 42 : 0;
            var message = e.Message;
            for (int i = 0; i < message.Length; ++i) hash = unchecked(hash * 31 + message[i]);
            return hash;
        }
    }

    public static int InvalidSurrogate(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "\"a\\uDFFF\""u8 : "\"\\uD800\""u8);
        reader.Read();
        try { return reader.GetString().Length; }
        catch (InvalidOperationException) { return -100 - (int)reader.BytesConsumed; }
    }

    public static int ResumeBeforeRead(int x)
    {
        var first = new Utf8JsonReader(x < 0 ? "[\"雪\""u8 : "[\"abc\""u8, false, default);
        first.Read();
        first.Read();
        var next = new Utf8JsonReader(",true]"u8, true, first.CurrentState);
        return next.GetString().Length;
    }

    public static int SplitEscape(int x)
    {
        var first = new Utf8JsonReader(x < 0 ? "[\"\\u96"u8 : "[\"\\u96ea"u8, false, default);
        if (!first.Read() || first.Read()) return -1;
        var next = new Utf8JsonReader("\"\\u96ea\"]"u8, true, first.CurrentState);
        if (!next.Read()) return -2;
        var text = next.GetString();
        return text[0] * 100 + (int)next.BytesConsumed;
    }

    public static int Recovery(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "[\"a\\uDFFF\",\"\\u96ea\",7]"u8 : "[\"\\uD800\",\"ok\",true]"u8);
        reader.Read();
        reader.Read();
        int acc = 0;
        try { return reader.GetString().Length; }
        catch (InvalidOperationException)
        {
            acc = (int)reader.TokenType * 10000 + (int)reader.TokenStartIndex * 100 +
                (int)reader.BytesConsumed + (reader.ValueIsEscaped ? 100000 : 0);
        }
        if (!reader.Read()) return -1;
        var ok = reader.GetString();
        if (!reader.Read()) return -2;
        try { return reader.GetString().Length; }
        catch (InvalidOperationException e)
        {
            acc = unchecked(acc * 31 + (e.Source == "System.Text.Json.Rethrowable" ? 7 : 0) +
                (int)reader.TokenType * 10 + (int)reader.BytesConsumed);
        }
        if (!reader.Read() || reader.TokenType != JsonTokenType.EndArray) return -3;
        return unchecked(acc * 17 + ok.Length * 13 + ok[0]);
    }

    public static int StaleEscaped(int x)
    {
        var first = new Utf8JsonReader(x < 0 ? "[\"\\u96ea\""u8 : "[\"a\\tb\""u8, false, default);
        first.Read();
        first.Read();
        var next = new Utf8JsonReader(",true]"u8, true, first.CurrentState);
        try { return next.GetString().Length; }
        catch (ArgumentOutOfRangeException) { return -5; }
    }
}
