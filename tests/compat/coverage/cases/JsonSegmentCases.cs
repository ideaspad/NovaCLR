using System;
using System.Text.Json;

public static class JsonSegmentCases
{
    public static int WhitespaceAndText(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? " \t\r\n\"ok\"   "u8 : "\t \n\"a\\tb\" \r\n"u8);
        if (!reader.Read()) return -1;
        int n = (int)reader.TokenStartIndex * 1000 + reader.ValueSpan.Length * 100 +
            (reader.ValueIsEscaped ? 50 : 0);
        if (reader.Read() || reader.ValueIsEscaped || reader.ValueSpan.Length != 0) return -2;
        return n + (int)reader.BytesConsumed;
    }

    public static int PartialProperty(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "{ \n\t\"key\""u8 : "{ \n\t\"ke"u8, false, default);
        if (!reader.Read() || reader.Read()) return -1;
        var next = new Utf8JsonReader("\"key\": true}"u8, true, reader.CurrentState);
        if (!next.Read() || !next.TrySkip()) return -2;
        return (int)reader.BytesConsumed * 1000 + (int)reader.TokenStartIndex * 100 +
            (int)reader.TokenType * 10 + (int)next.TokenType;
    }

    public static int CommaRollback(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "[ 1  , \t"u8 : "[ 1  , \t -1"u8, false, default);
        if (!reader.Read() || !reader.Read() || reader.Read()) return -1;
        var next = new Utf8JsonReader(", -12]"u8, true, reader.CurrentState);
        if (!next.Read()) return -2;
        return (int)reader.BytesConsumed * 1000 + (int)reader.TokenStartIndex * 100 +
            (int)reader.TokenType * 10 + next.ValueSpan.Length;
    }

    public static int SeparatedRoots(int x)
    {
        var reader = new Utf8JsonReader(x > 0 ? " 1 \t{}  23 \r\n"u8 : "[ ]\r\n \"two\"  \t"u8,
            new JsonReaderOptions { AllowMultipleValues = true });
        int n = 0;
        while (reader.Read())
            n = n * 23 + (int)reader.TokenType + (int)reader.TokenStartIndex;
        return n * 20 + (int)reader.BytesConsumed;
    }

    public static int InvalidKey(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "{   9}"u8 : "{ \n\tx}"u8);
        try
        {
            while (reader.Read()) { }
            return -1;
        }
        catch (JsonException)
        {
            return (int)reader.BytesConsumed * 100 + (int)reader.TokenStartIndex * 10 + reader.CurrentDepth;
        }
    }

    public static int MissingEnd(int x)
    {
        var reader = new Utf8JsonReader(x > 0 ? "[ \t  "u8 : "{\"a\": 2\r\n "u8);
        try
        {
            while (reader.Read()) { }
            return -1;
        }
        catch (JsonException)
        {
            return (int)reader.BytesConsumed * 100 + (int)reader.TokenType * 10 + reader.CurrentDepth;
        }
    }

    public static int WhitespaceContinuation(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "\r\n\t \t   -1"u8 : "\r\n\t \t   \"xy"u8, false, default);
        if (reader.Read()) return -1;
        var next = new Utf8JsonReader(x < 0 ? "-12"u8 : "\"xyz\""u8, true, reader.CurrentState);
        if (!next.Read()) return -2;
        return (int)reader.BytesConsumed * 100 + (int)reader.TokenStartIndex * 10 + (int)next.TokenType;
    }
}
