using System;
using System.Text.Json;

public static class JsonTextCases
{
    public static int Equality(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "\"\""u8 : x == 1 ? "\"abc\""u8 :
            x == -1 ? "\"雪\""u8 : x < 0 ? "\"before/after\""u8 : "\"0123456789abcdefghijklmnop\""u8);
        reader.Read();
        ReadOnlySpan<byte> text = x == 0 ? default : x == 1 ? "abc"u8 :
            x == -1 ? "雪"u8 : x < 0 ? "before/after"u8 : "0123456789abcdefghijklmnop"u8;
        return (reader.ValueTextEquals(text) ? 111 : 222) + (int)reader.BytesConsumed;
    }

    public static int Mismatch(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "\"1\""u8 : x == 1 ? "\"abc\""u8 :
            x == -1 ? "\"雪\""u8 : x < 0 ? "\"before/after\""u8 : "\"0123456789abcdefghijklmnop\""u8);
        reader.Read();
        ReadOnlySpan<byte> text = x == 0 ? default : x == 1 ? "Abc"u8 :
            x == -1 ? "雾"u8 : x < 0 ? "before/afte"u8 : "0123456789abcdefghijklmnoP"u8;
        return reader.ValueTextEquals(text) ? 333 : 444;
    }

    public static int Property(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "{\"雪\":0}"u8 : "{\"label\":true}"u8);
        reader.Read();
        reader.Read();
        var before = reader.BytesConsumed;
        var text = x == 0 ? "Label"u8 : x == -1 ? "雾"u8 : x < 0 ? "雪"u8 : "label"u8;
        bool ok = reader.ValueTextEquals(text);
        return (ok ? 50 : 0) + (int)reader.TokenType + (int)(reader.BytesConsumed - before);
    }

    public static int Escaped(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "\"a\\nb\""u8 : x == 1 ? "\"\\u96ea\""u8 :
            x == -1 ? "\"a\\/b\""u8 : x < 0 ? "\"\\ud83d\\ude80\""u8 : "\"q\\\"z\""u8);
        reader.Read();
        var text = x == 0 ? "a\nb"u8 : x == 1 ? "雪"u8 : x == -1 ? "a\\b"u8 :
            x < 0 ? "🚀"u8 : "qz"u8;
        return (reader.ValueTextEquals(text) ? 200 : 300) + (reader.ValueIsEscaped ? 9 : 0);
    }

    public static int TokenError(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "null"u8 : x == 1 ? "true"u8 :
            x == -1 ? "false"u8 : x < 0 ? "-42.5"u8 : "[]"u8);
        reader.Read();
        try
        {
            return reader.ValueTextEquals("name"u8) ? 1 : 2;
        }
        catch (InvalidOperationException e)
        {
            int hash = e.Source == "System.Text.Json.Rethrowable" ? (int)reader.TokenType : 0;
            string message = e.Message;
            for (int i = 0; i < message.Length; ++i) hash = unchecked(hash * 31 + message[i]);
            return hash;
        }
    }

    public static int StackSlice(int x)
    {
        var reader = new Utf8JsonReader("\"byte\""u8);
        reader.Read();
        Span<byte> buffer = stackalloc byte[6];
        buffer[1] = 98;
        buffer[2] = 121;
        buffer[3] = (byte)(x < 0 ? 84 : 116);
        buffer[4] = 101;
        return reader.ValueTextEquals(buffer.Slice(1, 4)) ? 98 : 99;
    }

    public static int Aliased(int x)
    {
        ReadOnlySpan<byte> input = "\"prefix\""u8;
        var reader = new Utf8JsonReader(input);
        reader.Read();
        return reader.ValueTextEquals(input.Slice(x < 0 ? 0 : 1, 6)) ? 71 : 72;
    }

    public static int EscapedStack(int x)
    {
        var reader = new Utf8JsonReader("{\"\\u0062yte\":false}"u8);
        reader.Read();
        reader.Read();
        Span<byte> buffer = stackalloc byte[6];
        buffer[1] = (byte)(x < 0 ? 66 : 98);
        buffer[2] = 121;
        buffer[3] = 116;
        buffer[4] = 101;
        return reader.ValueTextEquals(buffer.Slice(1, 4)) ? 201 : 202;
    }
}
