using System;
using System.Text.Json;

public static class JsonAdvanceCases
{
    public static int SingleRead(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "[1]"u8 : "true"u8);
        bool read = reader.Read();
        return (read ? 100 : 0) + (int)reader.TokenType * 10 + (int)reader.BytesConsumed;
    }

    public static int EmptyFinal(int x)
    {
        var input = x < 0 ? "  \t\n "u8 : ""u8;
        var reader = new Utf8JsonReader(input);
        try
        {
            return reader.Read() ? -1 : -2;
        }
        catch (JsonException)
        {
            return 1000 + (int)reader.BytesConsumed * 100 + (int)reader.TokenType * 10 + reader.CurrentDepth;
        }
    }

    public static int EmptyMultiple(int x)
    {
        var options = new JsonReaderOptions { AllowMultipleValues = true };
        var reader = new Utf8JsonReader(x < 0 ? "  \t"u8 : ""u8, options);
        bool first = reader.Read();
        bool again = reader.Read();
        return (first ? 100 : 0) + (again ? 10 : 0) + (int)reader.BytesConsumed;
    }

    public static int EmptyNonFinal(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "  \t"u8 : ""u8, false, default);
        if (reader.Read()) return -1;
        var next = new Utf8JsonReader("[false]"u8, true, reader.CurrentState);
        if (!next.Read() || !next.TrySkip()) return -2;
        return (int)reader.BytesConsumed * 100 + (int)next.BytesConsumed * 10 + (int)next.TokenType;
    }

    public static int PartialLexeme(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "[\"a"u8 : "[12"u8, false, default);
        if (!reader.Read() || reader.Read()) return -1;
        var next = new Utf8JsonReader(x == 0 ? "\"abc\"]"u8 : "123]"u8, true, reader.CurrentState);
        int n = (int)reader.BytesConsumed;
        while (next.Read()) n = n * 31 + (int)next.TokenType * 10 + next.CurrentDepth;
        return n;
    }

    public static int IncompleteFinal(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "["u8 : "{\"k\":"u8, true, default);
        try
        {
            while (reader.Read()) { }
            return -1;
        }
        catch (JsonException)
        {
            return reader.CurrentDepth * 100 + (int)reader.TokenType * 10 + reader.ValueSpan.Length;
        }
    }

    public static int RootsAndCopy(int x)
    {
        var options = new JsonReaderOptions { AllowMultipleValues = true };
        var reader = new Utf8JsonReader(x > 0 ? "[1,2] {}"u8 : "true false null"u8, options);
        if (!reader.Read()) return -1;
        var copy = reader;
        reader.Skip();
        int n = (int)copy.TokenType;
        while (reader.Read()) n = n * 17 + (int)reader.TokenType;
        return n + reader.ValueSpan.Length;
    }
}
