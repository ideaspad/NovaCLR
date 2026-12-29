using System;
using System.Text.Json;
using System.Text.Json.Nodes;

public static class JsonNodes32Cases
{
    private static int Hash(string text, int x)
    {
        for (int i = 0; i < text.Length; i++)
            x = unchecked(x * 31 + text[i]);
        return x;
    }

    public static int ReadWrite(int x)
    {
        var root = JsonNode.Parse("""{"name":"Nova","n":1,"flags":[true,false,null]}""");
        root["n"] = x;
        root["name"] = "CLR+雪";
        root["flags"][0] = false;
        root["flags"].AsArray().Add((JsonNode)x);
        return Hash(root.ToJsonString(), root.AsObject().Count);
    }

    public static int ParentPath(int x)
    {
        var obj = new JsonObject();
        var list = new JsonArray();
        obj.Add("a.b", list);
        list.Add((JsonNode)x);
        list.Add((JsonNode)null);
        var item = list[0];
        if (item.Parent != list || item.Root != obj) return 1;
        if (item.GetElementIndex() != 0 || list.GetPropertyName() != "a.b") return 2;
        return Hash(item.GetPath(), list.Count + (int)item.GetValueKind());
    }

    public static int ArrayMutations(int x)
    {
        var a = JsonNode.Parse("[1,2,3,4]"u8).AsArray();
        var item = a[1];
        if (!a.Contains(item) || a.IndexOf(item) != 1) return 1;
        if (!a.Remove(item) || item.Parent != null) return 2;
        a.Insert(0, item);
        a.RemoveRange(1, 2);
        a.RemoveAt(0);
        if (item.Parent != null || a.IndexOf(item) != -1) return 3;
        int hash = Hash(a.ToJsonString(), x);
        a.Clear();
        return hash + a.Count;
    }

    public static int ObjectMutations(int x)
    {
        var o = new JsonObject();
        o.Add("x", x);
        if (o.TryAdd("x", 5) || !o.TryAdd("y", null)) return 1;
        if (o.TryAdd("x", 99, out var index) || index != 0) return 2;
        if (!o.TryAdd("z", 4, out index) || index != 2) return 3;
        o.Insert(1, "key", "value");
        if (!o.ContainsKey("key") || o.IndexOf("x") != 0) return 4;
        o.SetAt(0, "new", "name");
        o.SetAt(1, 42);
        if (!o.Remove("y")) return 5;
        o.RemoveAt(2);
        if (!o.TryGetPropertyValue("key", out var item) || (int)item != 42) return 6;
        if (o.TryGetPropertyValue("absent", out var missing, out index) || missing != null || index != -1) return 7;
        int sum = Hash(o.ToJsonString(), x);
        o.Clear();
        return sum + o.Count;
    }

    public static int Cloning(int x)
    {
        var a = JsonNode.Parse("""{"a":[1,"z",null]}""");
        var b = a.DeepClone();
        if (!JsonNode.DeepEquals(a, b)) return 1;
        b["a"][0] = "changed";
        if (JsonNode.DeepEquals(a, b)) return 2;
        return Hash(b.ToJsonString(), (int)a["a"][0] + x);
    }

    public static int ElementCopy(int x)
    {
        using var doc = JsonDocument.Parse("""{"arr":[3],"name":"ok"}""");
        var value = doc.RootElement.Clone();
        var a = JsonArray.Create(value.GetProperty("arr"));
        var b = JsonObject.Create(value);
        var c = JsonValue.Create(value.GetProperty("name"));
        doc.Dispose();
        b["arr"] = a;
        b["name"] = c;
        return Hash(b.ToJsonString(), (string)c == "ok" ? x : 0);
    }

    public static int Formatting(int x)
    {
        var o = JsonNode.Parse("""{"a": "x", "b": [1,{"s":"<π>"}]}""");
        return Hash(o.ToString(), Hash(o["a"].ToString(), x));
    }

    public static int GenericValue(int x)
    {
        var a = new JsonArray();
        a.Add(x);
        a.Add(true);
        a.Add("text");
        var val = a[0].AsValue();
        if (!val.TryGetValue<int>(out var v)) return 1;
        int other = a[0].GetValue<int>();
        a[1].ReplaceWith(x);
        return unchecked(v + other + Hash(a.ToJsonString(), x));
    }

    public static int OptionsAndLookup(int x)
    {
        var options = new JsonNodeOptions { PropertyNameCaseInsensitive = true };
        var o = new JsonObject(options);
        o["Name"] = 3;
        if (o.TryAdd("NAME", 1) || !o.ContainsKey("name")) return 1;
        if (!options.PropertyNameCaseInsensitive || !o.Options.HasValue) return 2;
        return (int)o["nAmE"] + x;
    }

    public static int ParentGuard(int x)
    {
        var a = new JsonArray();
        var b = new JsonArray();
        JsonNode item = x;
        a.Add(item);
        try { b.Add(item); }
        catch (InvalidOperationException) { return item.Parent == a ? x : 1; }
        return 2;
    }

    public static int CycleGuard(int x)
    {
        var o = new JsonObject();
        var a = new JsonArray();
        o.Add("a", a);
        try { a.Add((JsonNode)o); }
        catch (InvalidOperationException) { return x; }
        return 1;
    }

    public static int WrongKind(int x)
    {
        try { return JsonNode.Parse("1").AsObject().Count; }
        catch (InvalidOperationException) { return x; }
    }

    public static int SmallValues(int x)
    {
        var result = new JsonArray();
        bool vbool = x < 0;
        JsonNode nbool = vbool;
        result.Add(nbool);
        result.Add((JsonNode)JsonValue.Create(vbool));
        if ((bool)nbool != vbool) return 1;
        byte vbyte = (byte)x;
        JsonNode nbyte = vbyte;
        result.Add(nbyte);
        result.Add((JsonNode)JsonValue.Create(vbyte));
        if ((byte)nbyte != vbyte) return 1;
        sbyte vsbyte = (sbyte)x;
        JsonNode nsbyte = vsbyte;
        result.Add(nsbyte);
        result.Add((JsonNode)JsonValue.Create(vsbyte));
        if ((sbyte)nsbyte != vsbyte) return 1;
        short vshort = (short)x;
        JsonNode nshort = vshort;
        result.Add(nshort);
        result.Add((JsonNode)JsonValue.Create(vshort));
        if ((short)nshort != vshort) return 1;
        ushort vushort = (ushort)x;
        JsonNode nushort = vushort;
        result.Add(nushort);
        result.Add((JsonNode)JsonValue.Create(vushort));
        if ((ushort)nushort != vushort) return 1;
        int vint = x;
        JsonNode nint = vint;
        result.Add(nint);
        result.Add((JsonNode)JsonValue.Create(vint));
        if ((int)nint != vint) return 1;
        return Hash(result.ToJsonString(), x);
    }

    public static int WideValues(int x)
    {
        var result = new JsonArray();
        uint vuint = (uint)x;
        JsonNode nuint = vuint;
        result.Add(nuint);
        result.Add((JsonNode)JsonValue.Create(vuint));
        if ((uint)nuint != vuint) return 1;
        long vlong = (long)x;
        JsonNode nlong = vlong;
        result.Add(nlong);
        result.Add((JsonNode)JsonValue.Create(vlong));
        if ((long)nlong != vlong) return 1;
        ulong vulong = (ulong)x;
        JsonNode nulong = vulong;
        result.Add(nulong);
        result.Add((JsonNode)JsonValue.Create(vulong));
        if ((ulong)nulong != vulong) return 1;
        float vfloat = 1.5f;
        JsonNode nfloat = vfloat;
        result.Add(nfloat);
        result.Add((JsonNode)JsonValue.Create(vfloat));
        if ((float)nfloat != vfloat) return 1;
        double vdouble = 3e-4d;
        JsonNode ndouble = vdouble;
        result.Add(ndouble);
        result.Add((JsonNode)JsonValue.Create(vdouble));
        if ((double)ndouble != vdouble) return 1;
        decimal vdecimal = 1.25m;
        JsonNode ndecimal = vdecimal;
        result.Add(ndecimal);
        result.Add((JsonNode)JsonValue.Create(vdecimal));
        if ((decimal)ndecimal != vdecimal) return 1;
        return Hash(result.ToJsonString(), x);
    }

    public static int TextValues(int x)
    {
        var result = new JsonArray();
        char vchar = '+';
        JsonNode nchar = vchar;
        result.Add(nchar);
        result.Add((JsonNode)JsonValue.Create(vchar));
        if ((char)nchar != vchar) return 1;
        string vstring = "A\u00e9";
        JsonNode nstring = vstring;
        result.Add(nstring);
        result.Add((JsonNode)JsonValue.Create(vstring));
        if ((string)nstring != vstring) return 1;
        Guid vGuid = new Guid("00112233-4455-6677-8899-aabbccddeeff");
        JsonNode nGuid = vGuid;
        result.Add(nGuid);
        result.Add((JsonNode)JsonValue.Create(vGuid));
        if ((Guid)nGuid != vGuid) return 1;
        DateTime vDateTime = new DateTime(2025, 1, 2, 3, 4, 5, DateTimeKind.Utc);
        JsonNode nDateTime = vDateTime;
        result.Add(nDateTime);
        result.Add((JsonNode)JsonValue.Create(vDateTime));
        DateTimeOffset vDateTimeOffset = new DateTimeOffset(2024, 2, 3, 4, 5, 6, TimeSpan.FromHours(2));
        JsonNode nDateTimeOffset = vDateTimeOffset;
        result.Add(nDateTimeOffset);
        result.Add((JsonNode)JsonValue.Create(vDateTimeOffset));
        return Hash(result.ToJsonString(), x);
    }

    public static int StreamInput(int x)
    {
        var input = new System.IO.MemoryStream();
        input.WriteByte((byte)'[');
        input.WriteByte((byte)'5');
        input.WriteByte((byte)']');
        input.Position = 0;
        var list = JsonNode.Parse(input);
        return x + (int)list[0] + (int)input.Position;
    }

    public static int DuplicateName(int x)
    {
        var o = new JsonObject();
        o.Add("key", 1);
        try { o.Add("key", 2); }
        catch (ArgumentException e) { return e.ParamName.Length + o.Count + x; }
        return 10;
    }

    public static int NullAndEmpty(int x)
    {
        var o = new JsonObject();
        o["missing"] = JsonValue.Create((string)null);
        o["none"] = JsonNode.Parse("null");
        if (o.Count != 2 || o["missing"] != null || o["none"] != null) return 1;
        if (o.Options.HasValue) return 2;
        return Hash(o.ToJsonString(), x);
    }

    public static int Reordered(int x)
    {
        var a = JsonNode.Parse("""{"a":1,"b":[false,"s"]}""");
        var b = JsonNode.Parse("""{"b":[false,"s"],"a":1.0}""");
        if (!JsonNode.DeepEquals(a, b)) return 1;
        b[1] = 7;
        return x + (int)b[1] + (int)a["a"];
    }

    public static int NodePath(int x)
    {
        var node = JsonNode.Parse("""{"a'b":{"c":[]}}""");
        node["a'b"]["c"].AsArray().Add((JsonNode)x);
        return Hash(node["a'b"]["c"][0].GetPath(), x);
    }

    public static int DictionarySpelling(int x)
    {
        var obj = new JsonObject(new JsonNodeOptions { PropertyNameCaseInsensitive = true });
        obj["Key"] = "old";
        var first = obj["KEY"];
        obj["key"] = "next";
        if (first.Parent != null || obj.Count != 1) return 1;
        return Hash(obj.ToJsonString(), x);
    }

    public static int RemoveOutOfBounds(int x)
    {
        var items = new JsonArray();
        items.Add(x);
        try { items.RemoveRange(1, 1); }
        catch (ArgumentOutOfRangeException) { return 1; }
        catch (ArgumentException) { return items.Count + x; }
        return 0;
    }

    public static int RemoveNegativeCount(int x)
    {
        var items = new JsonArray();
        try { items.RemoveRange(0, -1); }
        catch (ArgumentOutOfRangeException error) { return Hash(error.ParamName, x); }
        return 0;
    }

    public static int NullScalar(int x)
    {
        var item = JsonNode.Parse("null");
        try { return (int)item; }
        catch (NullReferenceException) { return x; }
    }

    public static int InvalidSurrogate(int x)
    {
        return Hash(JsonValue.Create('\ud800').ToJsonString(), x);
    }

    public static int NullableNumber(int x)
    {
        int? source = x;
        int? empty = null;
        JsonNode child = source;
        JsonNode absent = empty;
        if (JsonValue.Create(empty) != null || (int?)absent != null) return 1;
        int? result = (int?)child;
        return unchecked(result.GetValueOrDefault() * 5 + (int)JsonValue.Create(source));
    }
}
