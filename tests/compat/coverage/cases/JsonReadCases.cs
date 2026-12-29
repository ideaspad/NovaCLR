using System;
using System.Text.Json;

public static class JsonReadCases
{
    public static int DepthAndValue(int x)
    {
        var input = x == 0 ? " \n {}"u8 : x > 0 ? "\t[false, true, null]"u8 : "{\"k\": [1, {}]}"u8;
        var reader = new Utf8JsonReader(input);
        int n = 0;
        while (reader.Read())
        {
            var span = reader.ValueSpan;
            n = unchecked(n * 37 + reader.CurrentDepth * 1000 + span.Length * 10 +
                (span.Length == 0 ? 0 : span[0]));
        }
        return n;
    }

    public static int TrySkipCopy(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "{\"x\":[12,"u8 : "{\"x\":[12,{}]}"u8,
            x > 0, default);
        reader.Read();
        reader.Read();
        var saved = reader;
        bool ok = reader.TrySkip();
        int delta = (int)(reader.BytesConsumed - saved.BytesConsumed);
        return (ok ? 10000 : 0) + (int)reader.TokenType * 100 + delta * 10 + reader.CurrentDepth;
    }

    public static int ResumedDepth(int x)
    {
        var a = new Utf8JsonReader("[{"u8, false, default);
        a.Read();
        a.Read();
        var b = new Utf8JsonReader(x < 0 ? "},[]]"u8 : "\"a\":true}]"u8, true, a.CurrentState);
        int count = b.CurrentDepth;
        while (b.Read())
            count = unchecked(count * 7 + b.CurrentDepth + b.ValueSpan.Length);
        return count;
    }

    public static int SkipOrReject(int x)
    {
        var reader = new Utf8JsonReader("[1,{}]"u8, x >= 0, default);
        reader.Read();
        try
        {
            reader.Skip();
            return (int)reader.BytesConsumed + 100 * reader.CurrentDepth;
        }
        catch (InvalidOperationException)
        {
            return -(int)reader.BytesConsumed;
        }
    }

    public static int RetryProperty(int x)
    {
        var first = new Utf8JsonReader(x < 0 ? "{\"a\":[12,{"u8 : "{\"a\":"u8, false, default);
        first.Read();
        first.Read();
        var before = first.ValueSpan;
        if (first.TrySkip() || first.TrySkip()) return -1;
        int value = (int)first.TokenType * 10000 + (int)first.BytesConsumed * 100 +
            first.CurrentDepth * 10 + first.ValueSpan.Length;
        if (first.ValueSpan[0] != before[0]) return -2;
        var next = new Utf8JsonReader(x == 0 ? "true}"u8 : "[12,{}]}"u8, true, first.CurrentState);
        if (!next.TrySkip()) return -3;
        int end = (int)next.BytesConsumed * 100 + next.CurrentDepth * 10 + (int)next.TokenType;
        return value * 1000 + end;
    }

    public static int FailedReadSpan(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "[true,\"ab"u8 : "false "u8, x >= 0, default);
        reader.Read();
        if (x < 0) reader.Read();
        var original = reader;
        if (reader.Read()) return -1;
        return reader.ValueSpan.Length * 10000 + original.ValueSpan.Length * 100 +
            (int)reader.BytesConsumed * 10 + reader.CurrentDepth;
    }

    public static int InvalidNestedRead(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "[[1],}"u8 : "{\"a\":[true,}"u8, true, default);
        reader.Read();
        var copy = reader;
        try
        {
            if (x == 0) reader.Skip();
            else reader.TrySkip();
            return -1;
        }
        catch (JsonException)
        {
            return copy.CurrentDepth * 1000 + (int)copy.BytesConsumed * 100 +
                reader.CurrentDepth * 10 + (int)reader.TokenType;
        }
    }

    public static int SkipPartialError(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "null"u8 : "["u8, false, default);
        reader.Read();
        try
        {
            reader.Skip();
            return -1;
        }
        catch (InvalidOperationException e)
        {
            return (e.Source == "System.Text.Json.Rethrowable" ? 10000 : 0) +
                e.Message.Length * 100 + reader.CurrentDepth * 10 + (int)reader.TokenType;
        }
    }

    public static int SkipScalar(int x)
    {
        var reader = new Utf8JsonReader(x > 0 ? "[55]"u8 : "[null]"u8, x >= 0, default);
        if (!reader.TrySkip()) return -1;
        reader.Read();
        reader.Read();
        var copy = reader;
        bool ok = reader.TrySkip();
        return (ok ? 10000 : 0) + (int)reader.TokenType * 100 + reader.CurrentDepth * 10 +
            (int)(copy.BytesConsumed - reader.BytesConsumed);
    }

    public static int EscapedContinuation(int x)
    {
        var reader = new Utf8JsonReader("[\"a\\nb\""u8, false, default);
        reader.Read();
        reader.Read();
        var saved = reader;
        if (x < 0 && reader.Read()) return -1;
        var resumed = new Utf8JsonReader("]"u8, true, reader.CurrentState);
        int n = (saved.ValueIsEscaped ? 10000 : 0) + (reader.ValueIsEscaped ? 1000 : 0) +
            (resumed.ValueIsEscaped ? 100 : 0) + reader.ValueSpan.Length * 10 + resumed.ValueSpan.Length;
        if (!resumed.Read()) return -2;
        return n + resumed.CurrentDepth;
    }

    public static int FailedReadClears(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "[\"a\\nb\",}"u8 : "[\"a\\nb\"]!"u8);
        reader.Read();
        reader.Read();
        if (x >= 0) reader.Read();
        var copy = reader;
        try
        {
            reader.Read();
            return -1;
        }
        catch (JsonException)
        {
            return copy.ValueSpan.Length * 1000 + (reader.ValueIsEscaped ? 100 : 0) +
                reader.ValueSpan.Length * 10 + reader.CurrentDepth;
        }
    }

    public static int DepthAtOpen(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "[{"u8 : "["u8, false, default);
        reader.Read();
        if (x < 0) reader.Read();
        return reader.CurrentDepth;
    }

    public static int PartialRollback(int x)
    {
        var reader = new Utf8JsonReader(x < 0 ? "{\"a\":[true"u8 : "{\"a\":[false]"u8, false, default);
        reader.Read();
        reader.Read();
        bool ok = reader.TrySkip();
        return (ok ? 100 : 0) + (int)reader.TokenType * 10 + reader.CurrentDepth;
    }

    public static int EscapedPropertyRollback(int x)
    {
        var input = x < 0 ? "{\"a\\nb\":"u8 : "{\"a\\nb\":[null,"u8;
        var reader = new Utf8JsonReader(input, false, default);
        reader.Read();
        reader.Read();
        if (reader.TrySkip()) return -1;
        var next = new Utf8JsonReader("[1]}"u8, true, reader.CurrentState);
        int n = (reader.ValueIsEscaped ? 10000 : 0) + (next.ValueIsEscaped ? 1000 : 0) +
            reader.ValueSpan.Length * 100 + next.ValueSpan.Length * 10 + reader.CurrentDepth;
        return next.TrySkip() ? n + (int)next.BytesConsumed : -2;
    }

    public static int DeepContinuation(int x)
    {
        var options = new JsonReaderOptions { MaxDepth = 96 };
        var head = new Utf8JsonReader("[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[["u8,
            false, new JsonReaderState(options));
        while (head.Read()) { }
        var next = new Utf8JsonReader("1]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]"u8,
            true, head.CurrentState);
        int depth = head.CurrentDepth;
        if (x < 0)
        {
            next.Skip();
        }
        else if (!next.TrySkip()) return -1;
        int after = next.CurrentDepth;
        int count = 0;
        while (next.Read()) ++count;
        return depth * 10000 + after * 100 + count;
    }
}
