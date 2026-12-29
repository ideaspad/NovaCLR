using System;
using System.Text.Json;

public static class JsonBooleanCases
{
    public static int BooleanPair(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "[ true, false ]"u8 : "[false, true]"u8);
        reader.Read();
        reader.Read();
        var first = reader;
        reader.Read();
        return (first.GetBoolean() ? 100 : 0) + (reader.GetBoolean() ? 10 : 0)
            + (int)(reader.TokenStartIndex - first.TokenStartIndex);
    }

    public static int InvalidBoolean(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "42"u8 : x == 1 ? "\"ok\""u8 :
            x == -1 ? "null"u8 : x < 0 ? "[1]"u8 : "{}"u8);
        reader.Read();
        try
        {
            return reader.GetBoolean() ? 1 : 0;
        }
        catch (InvalidOperationException e)
        {
            string message = e.Message;
            int hash = e.Source == "System.Text.Json.Rethrowable" ? 1 : 0;
            for (int i = 0; i < message.Length; i++)
                hash = unchecked(hash * 31 + message[i]);
            return hash;
        }
    }

    public static int BooleanPosition(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "{\"a\":  true}"u8 : "[  42, false ]"u8);
        if (x != 0)
        {
            reader.Read();
            reader.Read();
        }
        try
        {
            return reader.GetBoolean() ? 1 : 0;
        }
        catch (InvalidOperationException e)
        {
            int marker = e.Message.Length * 10000 + (int)reader.TokenType * 1000
                + (int)reader.TokenStartIndex * 100 + (int)reader.BytesConsumed * 10;
            reader.Read();
            return marker + (int)reader.TokenType;
        }
    }
}
