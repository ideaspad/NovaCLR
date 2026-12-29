using System;
using System.Text.Json;
using System.Text.Json.Nodes;

public static class JsonStream32Cases
{
    public static int TokenOffsets(int x)
    {
        var reader = new Utf8JsonReader("""{"id":-4,"a":[true,false,null,"s\u006e"],"b":{}}"""u8);
        while (reader.Read())
        {
            if (reader.HasValueSequence || !reader.IsFinalBlock) return 1;
            x = unchecked(x * 31 + (int)reader.TokenType * 17 + reader.CurrentDepth +
                (int)reader.TokenStartIndex + (int)reader.BytesConsumed + reader.ValueSpan.Length);
            if (reader.ValueIsEscaped) x = unchecked(x * 5);
        }
        return x;
    }

    public static int ValueAccess(int x)
    {
        var reader = new Utf8JsonReader("""["\u00e9!",true,null,"YWJj"]"""u8);
        reader.Read();
        reader.Read();
        if (!reader.ValueTextEquals("é!") || !reader.ValueTextEquals("é!"u8) ||
            !reader.ValueTextEquals("é!".AsSpan())) return 1;
        var bytes = new byte[5];
        var chars = new char[3];
        int c = reader.CopyString(chars);
        int b = reader.CopyString(bytes);
        int n = reader.GetString().Length;
        reader.Read();
        if (!reader.GetBoolean()) return 2;
        reader.Read();
        if (reader.GetString() != null) return 3;
        reader.Read();
        var blob = reader.GetBytesFromBase64();
        return x + blob[2] + n + b + c + chars[0] + bytes[1];
    }

    public static int Resume(int x)
    {
        var r = new Utf8JsonReader("[1, 2"u8, false, default);
        if (!r.Read() || r.TrySkip()) return 1;
        if (!r.Read() || r.GetInt32() != 1 || r.Read()) return 2;
        int previous = (int)r.BytesConsumed;
        var state = r.CurrentState;
        var next = new Utf8JsonReader(", 2,3]"u8, true, state);
        int sum = 0;
        while (next.Read())
            if (next.TokenType == JsonTokenType.Number) sum += next.GetInt32();
        return x + previous * 7 + sum + (int)next.BytesConsumed;
    }

    public static int SkipAndCopy(int x)
    {
        var reader = new Utf8JsonReader("""{"k":[1,{"n":4}],"v":7}"""u8);
        reader.Read();
        reader.Read();
        var copy = reader;
        reader.Skip();
        reader.Read();
        if (!reader.ValueTextEquals("v") || !copy.ValueTextEquals("k")) return 1;
        reader.Read();
        if (!copy.TrySkip() || copy.TokenType != JsonTokenType.EndArray) return 2;
        return x + reader.GetInt32() + (int)copy.BytesConsumed;
    }

    public static int Configured(int x)
    {
        var cfg = new JsonReaderOptions
        {
            MaxDepth = 7,
            AllowMultipleValues = true,
            AllowTrailingCommas = true,
            CommentHandling = JsonCommentHandling.Allow
        };
        var state = new JsonReaderState(cfg);
        var snapshot = state.Options;
        if (!snapshot.AllowMultipleValues || !snapshot.AllowTrailingCommas || snapshot.MaxDepth != 7 ||
            snapshot.CommentHandling != JsonCommentHandling.Allow) return 1;
        var reader = new Utf8JsonReader("[1, /*note*/ 2,] true 7"u8, true, state);
        while (reader.Read())
        {
            if (reader.TokenType == JsonTokenType.Comment) x += reader.GetComment().Length;
            if (reader.TokenType == JsonTokenType.Number) x += reader.GetInt32();
        }
        return x + (int)reader.BytesConsumed;
    }

    public static int Integers(int x)
    {
        var r = new Utf8JsonReader("[-7,254,-256,31000,-42,3000000000,-7000000000,10000000000]"u8);
        r.Read();
        r.Read();
        if (!r.TryGetSByte(out var a) || a != r.GetSByte()) return 1;
        r.Read();
        if (!r.TryGetByte(out var b) || b != r.GetByte()) return 2;
        r.Read();
        if (!r.TryGetInt16(out var c) || c != r.GetInt16()) return 3;
        r.Read();
        if (!r.TryGetUInt16(out var d) || d != r.GetUInt16()) return 4;
        r.Read();
        if (!r.TryGetInt32(out var e) || e != r.GetInt32()) return 5;
        r.Read();
        if (!r.TryGetUInt32(out var f) || f != r.GetUInt32()) return 6;
        r.Read();
        if (!r.TryGetInt64(out var g) || g != r.GetInt64()) return 7;
        r.Read();
        if (!r.TryGetUInt64(out var h) || h != r.GetUInt64()) return 8;
        return unchecked(x + a + b + c + d + e + (int)f + (int)g + (int)h);
    }

    public static int Numbers(int x)
    {
        var r = new Utf8JsonReader("[-3.25,42.5,1.75e2]"u8);
        r.Read();
        r.Read();
        if (!r.TryGetDecimal(out var a) || a != r.GetDecimal()) return 1;
        r.Read();
        if (!r.TryGetSingle(out var b) || b != r.GetSingle()) return 2;
        r.Read();
        if (!r.TryGetDouble(out var c) || c != r.GetDouble()) return 3;
        return x + (int)a + (int)b + (int)c;
    }

    public static int Identifiers(int x)
    {
        var reader = new Utf8JsonReader("""["00112233-4455-6677-8899-aabbccddeeff","wrong"]"""u8);
        reader.Read();
        reader.Read();
        if (!reader.TryGetGuid(out var id) || reader.GetGuid() != id) return 1;
        reader.Read();
        return reader.TryGetGuid(out id) || id != Guid.Empty ? 2 : x;
    }

    public static int ParseNested(int x)
    {
        var r = new Utf8JsonReader("""[{"a":1},[2,3],{"data":"x"}]"""u8);
        r.Read();
        r.Read();
        using var doc = JsonDocument.ParseValue(ref r);
        r.Read();
        var e = JsonElement.ParseValue(ref r);
        r.Read();
        var n = JsonNode.Parse(ref r);
        r.Read();
        return x + doc.RootElement.GetProperty("a").GetInt32() + e[0].GetInt32() +
            (int)r.BytesConsumed + ((string)n["data"]).Length;
    }

    public static int RejectToken(int x)
    {
        var reader = new Utf8JsonReader("true"u8);
        reader.Read();
        try { return reader.GetByte(); }
        catch (InvalidOperationException) { return x + 7; }
    }

    public static int RejectTruncated(int x)
    {
        var reader = new Utf8JsonReader("[1,"u8);
        try { while (reader.Read()) x++; }
        catch (JsonException) { return x; }
        return -1;
    }

    public static int PartialAfterSpace(int x)
    {
        var first = new Utf8JsonReader("[ 1 "u8, false, default);
        first.Read();
        first.Read();
        if (first.Read()) return 1;
        var next = new Utf8JsonReader(",2]"u8, true, first.CurrentState);
        next.Read();
        return x + (int)first.BytesConsumed + next.GetInt32() + (int)next.TokenStartIndex;
    }

    public static int SplitProperty(int x)
    {
        var first = new Utf8JsonReader("""{"k":"""u8, false, default);
        while (first.Read()) x += (int)first.TokenType;
        var next = new Utf8JsonReader("27}"u8, true, first.CurrentState);
        if (next.TokenType != JsonTokenType.PropertyName || next.CurrentDepth != 1) return 1;
        return x + JsonElement.ParseValue(ref next).GetInt32();
    }

    public static int PartialSkip(int x)
    {
        var reader = new Utf8JsonReader("[true"u8, false, default);
        reader.Read();
        try { reader.Skip(); }
        catch (InvalidOperationException) { return x + (int)reader.BytesConsumed; }
        return 1;
    }

    public static int ShortDestination(int x)
    {
        var r = new Utf8JsonReader("\"abc\""u8);
        r.Read();
        try { return r.CopyString(new char[2]); }
        catch (ArgumentException error) { return x + error.ParamName.Length; }
    }

    public static int Overflow(int x)
    {
        var r = new Utf8JsonReader("257"u8);
        r.Read();
        if (r.TryGetByte(out var b) || b != 0) return 1;
        try { return r.GetByte(); }
        catch (FormatException) { return x + (int)r.BytesConsumed; }
    }

    public static int MultipleRoots(int x)
    {
        var options = new JsonReaderOptions { AllowMultipleValues = true, CommentHandling = JsonCommentHandling.Skip };
        var r = new Utf8JsonReader(" /* ok */ 1 \n 2 // note\n 3 "u8, options);
        while (r.Read()) x = unchecked(x * 11 + r.GetInt32());
        return x + (int)r.BytesConsumed;
    }
}
