using System;
using System.Text.Json;

public static class JsonReader32Cases
{
    public static int Document(int x)
    {
        using var doc = JsonDocument.Parse("""{"a":1,"a":2,"list":[true,false,null,"なまえ"]}""");
        var root = doc.RootElement;
        var list = root.GetProperty("list");
        var count = list.GetArrayLength() + root.GetPropertyCount();
        if (list[0].GetBoolean() && !list[1].GetBoolean() && list[2].GetString() == null)
            count += root.GetProperty("a").GetInt32() + list[3].GetString().Length;
        return count + (int)list[2].ValueKind + x;
    }

    public static int Detached(int x)
    {
        var doc = JsonDocument.Parse("""{"key":[1,2,3]}""");
        var root = doc.RootElement;
        var copy = root.GetProperty("key"u8).Clone();
        doc.Dispose();
        doc.Dispose();
        try { return root.GetPropertyCount(); }
        catch (ObjectDisposedException) { return copy[1].GetByte() + copy.GetRawText().Length + x; }
    }

    public static int PropertySearch(int x)
    {
        var root = JsonElement.Parse("""{"key":"\u00e9\ud83d\udc31","n":null}"""u8);
        if (!root.TryGetProperty("key", out var a) || !a.ValueEquals("é🐱"u8)) return 1;
        if (!root.TryGetProperty("key"u8, out var b) || !b.ValueEquals("é🐱".AsSpan())) return 2;
        if (!root.TryGetProperty("n".AsSpan(), out var n) || !n.ValueEquals((string)null)) return 3;
        if (root.TryGetProperty("missing", out var missing)) return 4;
        return (int)missing.ValueKind + root.GetProperty("key".AsSpan()).GetString().Length + x;
    }

    public static int SignedAndUnsigned(int x)
    {
        var nums = JsonElement.Parse("[-1,255,-300,65535,-2147483648,4294967295,-9223372036854775808,18446744073709551615]".AsSpan());
        return x ^ nums[0].GetSByte() ^ nums[1].GetByte() ^ nums[2].GetInt16() ^ nums[3].GetUInt16() ^
            nums[4].GetInt32() ^ (int)nums[5].GetUInt32() ^ (int)nums[6].GetInt64() ^ (int)nums[7].GetUInt64();
    }

    public static int TryIntegers(int x)
    {
        var values = JsonElement.Parse("[258,-1,123,0.25]");
        if (values[0].TryGetByte(out var overflow)) return 0;
        if (values[1].TryGetUInt16(out var negative)) return 1;
        if (!values[1].TryGetSByte(out var sign)) return 2;
        if (!values[0].TryGetInt16(out var small)) return 3;
        if (!values[2].TryGetUInt32(out var number)) return 4;
        if (values[3].TryGetInt32(out var fraction)) return 5;
        return x + overflow + negative + sign + small + (int)number + fraction;
    }

    public static int Numbers(int x)
    {
        var array = JsonElement.Parse("[1.25e2,-2.25E+1,3.75]");
        return (int)array[0].GetDouble() + (int)array[1].GetSingle() + (int)array[2].GetDecimal() + x;
    }

    public static int Identifiers(int x)
    {
        var a = JsonElement.Parse("""["00112233-4455-6677-8899-aabbccddeeff","oops"]""");
        if (a[1].TryGetGuid(out var empty) || empty != Guid.Empty) return 1;
        if (!a[0].TryGetGuid(out var value)) return 2;
        return value == a[0].GetGuid() ? x : 3;
    }

    public static int Enumerate(int x)
    {
        using var doc = JsonDocument.Parse("""[{"a": true, "b": false, "c": null}, {"a": "abc"}]""");
        foreach (var obj in doc.RootElement.EnumerateArray())
        {
            foreach (var p in obj.EnumerateObject())
            {
                if (p.NameEquals("a")) x += 1;
                if (p.NameEquals("b"u8)) x += 2;
                if (p.NameEquals("c".AsSpan())) x += 3;
                x = unchecked(x * 31 + p.Name.Length + p.Value.ToString().Length + p.ToString().Length);
            }
        }
        return x;
    }

    public static int EnumeratorCopies(int x)
    {
        var root = JsonElement.Parse("""[{"id":7},{"id":8}]""");
        var items = root.EnumerateArray();
        items.MoveNext();
        var copy = items;
        items.MoveNext();
        var keys = copy.Current.EnumerateObject();
        keys.MoveNext();
        int first = keys.Current.Value.GetInt32();
        keys.Reset();
        items.Reset();
        keys.Dispose();
        items.Dispose();
        return first + copy.Current.GetProperty("id").GetInt32() + x;
    }

    public static int Options(int x)
    {
        var opts = new JsonDocumentOptions();
        opts.CommentHandling = JsonCommentHandling.Skip;
        opts.AllowTrailingCommas = true;
        opts.AllowDuplicateProperties = false;
        opts.MaxDepth = 5;
        var el = JsonElement.Parse("""[/* note */"//",2,]""", opts);
        if (!opts.AllowTrailingCommas || opts.AllowDuplicateProperties) return 0;
        return el.GetRawText().Length + opts.MaxDepth + (int)opts.CommentHandling + x;
    }

    public static int DuplicateKeys(int x)
    {
        try { return JsonElement.Parse("""{"x":1,"\u0078":2}""",
            new JsonDocumentOptions { AllowDuplicateProperties = false }).GetPropertyCount(); }
        catch (JsonException) { return x + 3; }
    }

    public static int InvalidJson(int x)
    {
        try { return JsonDocument.Parse("[{}] extra").RootElement.GetArrayLength(); }
        catch (JsonException) { return x + 4; }
    }

    public static int InvalidKind(int x)
    {
        try { return JsonElement.Parse("false").GetInt32(); }
        catch (InvalidOperationException) { return x + 5; }
    }

    public static int InvalidIndex(int x)
    {
        try { return JsonElement.Parse("[0]")[1].GetInt32(); }
        catch (IndexOutOfRangeException) { return x + 6; }
    }

    public static int InvalidRange(int x)
    {
        try { return JsonElement.Parse("256").GetByte(); }
        catch (FormatException) { return x + 7; }
    }

    public static int StreamAndMemory(int x)
    {
        var bytes = new byte[8];
        bytes[0] = 239;
        bytes[1] = 187;
        bytes[2] = 191;
        bytes[3] = (byte)'[';
        bytes[4] = (byte)'1';
        bytes[5] = (byte)'2';
        bytes[6] = (byte)'3';
        bytes[7] = (byte)']';
        var stream = new System.IO.MemoryStream(bytes);
        using var a = JsonDocument.Parse(stream);
        using var b = JsonDocument.Parse(bytes.AsMemory(3, 5));
        using var c = JsonDocument.Parse("x[123]y".AsMemory(1, 5));
        return x + a.RootElement[0].GetInt32() + b.RootElement[0].GetInt32() +
            c.RootElement[0].GetInt32() + (int)stream.Position;
    }

    public static int DeepComparison(int x)
    {
        using var doc = JsonDocument.Parse("""[{"a":0.01,"b":[-0,"x"],"a":1e80},{"b":[0,"\u0078"],"a":1e-2,"a":10e79},{"a":1e80,"b":[0,"x"],"a":0.01}]""");
        var list = doc.RootElement;
        if (!JsonElement.DeepEquals(list[0], list[1])) return 1;
        if (JsonElement.DeepEquals(list[0], list[2])) return 2;
        if (JsonElement.DeepEquals(JsonElement.Parse("9007199254740993"), JsonElement.Parse("9007199254740992"))) return 3;
        return x;
    }

    public static int NullableText(int x)
    {
        var obj = JsonElement.Parse("""{"": "", "n":null}""");
        var props = obj.EnumerateObject();
        props.MoveNext();
        if (!props.Current.NameEquals((string)null) || !props.Current.Value.ValueEquals((string)null)) return 1;
        var n = obj.GetProperty("n");
        if (!n.ValueEquals((string)null) || n.ValueEquals("") || n.ValueEquals("".AsSpan())) return 2;
        return x;
    }

    public static int Blob(int x)
    {
        var bytes = JsonElement.Parse("\"\\u0059W JjZA==\"").GetBytesFromBase64();
        return x + bytes[0] * 7 + bytes[3] + bytes.Length;
    }

    public static int DecimalRange(int x)
    {
        var decimals = JsonElement.Parse("[2e2,1e100]");
        if (!decimals[0].TryGetDecimal(out var amount)) return 1;
        if (decimals[1].TryGetDecimal(out var overflow)) return 2;
        return x + (int)amount + (int)overflow;
    }

    public static int MaxDepth(int x)
    {
        try { return JsonDocument.Parse("[[1]]", new JsonDocumentOptions { MaxDepth = 1 }).RootElement.GetArrayLength(); }
        catch (JsonException) { return x; }
    }

    public static int OptionBounds(int x)
    {
        var options = new JsonDocumentOptions();
        try { options.CommentHandling = JsonCommentHandling.Allow; }
        catch (ArgumentOutOfRangeException e) { return e.ParamName.Length + x; }
        return 10;
    }

    public static int MissingKey(int x)
    {
        try { return JsonElement.Parse("{}").GetProperty("k").GetInt32(); }
        catch (System.Collections.Generic.KeyNotFoundException) { return x; }
    }

    public static int WideResults(int x)
    {
        var numbers = JsonElement.Parse("[-2147483649,18446744073709551615,3.5,1.25e1]");
        if (!numbers[0].TryGetInt64(out var a) || !numbers[1].TryGetUInt64(out var b)) return 1;
        if (!numbers[2].TryGetSingle(out var c) || !numbers[3].TryGetDouble(out var d)) return 2;
        return (int)a ^ (int)b ^ (int)c ^ (int)d ^ x;
    }
}
