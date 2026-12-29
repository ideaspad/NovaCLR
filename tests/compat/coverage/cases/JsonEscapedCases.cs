using System;
using System.Text.Json;

public static class JsonEscapedCases
{
    public static int Prefix(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "\"a\\nb\""u8 : x == 1 ? "\"雪\\u96ea\""u8 :
            x == -1 ? "\"pre\\uD83D\\uDE80\\n\""u8 : x < 0 ? "\"a\\\"b\""u8 : "\"long enough prefix\\/z\""u8);
        reader.Read();
        ReadOnlySpan<byte> other = x == 0 ? "a\nb"u8 : x == 1 ? "雪雪"u8 : x == -1 ? "pre🚀\n"u8 :
            x < 0 ? "a\\b"u8 : "long enough prefix/z"u8;
        return (reader.ValueTextEquals(other) ? 500 : 100) + reader.ValueSpan.Length;
    }

    public static int PrefixFailure(int x)
    {
        var reader = new Utf8JsonReader("\"ab\\ud800\""u8);
        reader.Read();
        ReadOnlySpan<byte> text = x == 0 ? default : x == 1 ? "this is too long"u8 :
            x == -1 ? "Abx"u8 : x < 0 ? "a"u8 : "ax"u8;
        try
        {
            return reader.ValueTextEquals(text) ? 3 : 4;
        }
        catch (InvalidOperationException) { return -5; }
    }

    public static int InvalidSuffix(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "\"ab\\udfff\""u8 : "\"ab\\ud800\""u8);
        reader.Read();
        try
        {
            return reader.ValueTextEquals("aba"u8) ? 1 : 2;
        }
        catch (InvalidOperationException) { return 300 + (int)reader.BytesConsumed; }
    }

    public static int ResumeBeforeRead(int x)
    {
        var first = new Utf8JsonReader("[\"pre\\n\""u8, false, default);
        first.Read();
        first.Read();
        var second = new Utf8JsonReader(",true]"u8, true, first.CurrentState);
        ReadOnlySpan<byte> other = x < 0 ? default : "pre\n"u8;
        int result;
        try
        {
            result = second.ValueTextEquals(other) ? 100 : 200;
        }
        catch (ArgumentOutOfRangeException) { result = 300; }
        if (!second.Read()) return -1;
        return result + (int)second.TokenType + second.ValueSpan.Length;
    }

    public static int SplitProperty(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "{ \"key\\u9"u8 : "{ \"key\\u96ea\""u8, false, default);
        if (!reader.Read() || reader.Read()) return -1;
        var next = new Utf8JsonReader("\"key\\u96ea\":true}"u8, true, reader.CurrentState);
        if (!next.Read()) return -2;
        int n = next.ValueTextEquals(x < 0 ? "key雪"u8 : "key雾"u8) ? 600 : 800;
        return n + (int)reader.BytesConsumed * 10 + (int)next.BytesConsumed;
    }

    public static int SplitValue(int x)
    {
        var first = new Utf8JsonReader(x < 0 ? "[1, \"a\\"u8 : "[1, \"a\\u00"u8, false, default);
        if (!first.Read() || !first.Read() || first.Read()) return -1;
        var next = new Utf8JsonReader(", \"a\\u0062c\"]"u8, true, first.CurrentState);
        if (!next.Read()) return -2;
        Span<byte> bytes = stackalloc byte[5];
        bytes[1] = 97;
        bytes[2] = (byte)(x < 0 ? 98 : 99);
        bytes[3] = 99;
        int n = next.ValueTextEquals(bytes.Slice(1, 3)) ? 500 : 600;
        return n + (int)first.BytesConsumed * 10 + (int)next.TokenStartIndex;
    }
}
