using System;
using System.IO;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.Json.Serialization;

public static class JsonString32Cases
{
    public static int Raw(int x)
    {
        var stream = new MemoryStream();
        var w = new Utf8JsonWriter(stream);
        w.WriteStartArray();
        w.WriteRawValue("[ 1, 2 ]");
        w.WriteRawValue("XfalseY".AsSpan(1, 5));
        w.WriteRawValue(Encoding.UTF8.GetBytes(" 0 "));
        w.WriteRawValue("unquoted", true);
        w.WriteEndArray();
        w.Flush();
        return Encoding.UTF8.GetString(stream.ToArray()) == "[[ 1, 2 ],false, 0 ,unquoted]" ? x + 4 : -1;
    }

    public static int InvalidRaw(int x)
    {
        var w = new Utf8JsonWriter(new MemoryStream());
        try { w.WriteRawValue("[1,"); }
        catch (JsonException) { return x + w.BytesPending; }
        return 120;
    }

    public static int EmptyRaw(int x)
    {
        var w = new Utf8JsonWriter(new MemoryStream());
        try { w.WriteRawValue(""); }
        catch (ArgumentException) { return x + 1; }
        return 120;
    }

    public static int Segments(int x)
    {
        var stream = new MemoryStream();
        var w = new Utf8JsonWriter(stream);
        w.WriteStartArray();
        w.WriteStringValueSegment("A&".AsSpan(), false);
        int n = w.BytesPending;
        w.WriteStringValueSegment("B".AsSpan(), true);
        w.WriteBase64StringSegment(Encoding.UTF8.GetBytes("A"), false);
        n += w.BytesPending;
        w.WriteBase64StringSegment(Encoding.UTF8.GetBytes("BCD"), true);
        w.WriteEndArray();
        w.Flush();
        return Encoding.UTF8.GetString(stream.ToArray()) == "[\"A\\u0026B\",\"QUJDRA==\"]" ? x + n : -1;
    }

    public static int SplitUtf8(int x)
    {
        var stream = new MemoryStream();
        var w = new Utf8JsonWriter(stream);
        var bytes = Encoding.UTF8.GetBytes("éπ");
        w.WriteStringValueSegment(bytes.AsSpan(0, 1), false);
        int n = w.BytesPending;
        w.WriteStringValueSegment(bytes.AsSpan(1), true);
        w.Flush();
        return Encoding.UTF8.GetString(stream.ToArray()) == "\"\\u00E9\\u03C0\"" ? x + n : -1;
    }

    public static int Encoded(int x)
    {
        var t = JsonEncodedText.Encode("πA");
        var bytes = t.EncodedUtf8Bytes;
        return x + bytes[0] + bytes[bytes.Length - 1] + bytes.Length;
    }

    public static int Serialize(int x)
    {
        var stream = new MemoryStream();
        var w = new Utf8JsonWriter(stream);
        w.WriteStartArray();
        JsonSerializer.Serialize(w, x);
        int count = w.BytesPending + (int)w.BytesCommitted * 2;
        JsonSerializer.Serialize(w, 7, typeof(int));
        w.WriteEndArray();
        w.Flush();
        stream.Position = 0;
        return JsonDocument.Parse(stream).RootElement[0].GetInt32() + count;
    }

    public static int Document(int x)
    {
        var stream = new MemoryStream();
        var w = new Utf8JsonWriter(stream);
        var doc = JsonDocument.Parse("{ \"a\": 1.50,\"b\": [false,null,\"é\"] }");
        w.WriteStartArray();
        doc.WriteTo(w);
        doc.RootElement.GetProperty("b").WriteTo(w);
        w.WriteStartObject();
        var it = doc.RootElement.EnumerateObject();
        it.MoveNext();
        it.Current.WriteTo(w);
        w.WriteEndObject();
        w.WriteEndArray();
        w.Flush();
        stream.Position = 0;
        var root = JsonDocument.Parse(stream).RootElement;
        return x + root[0].GetPropertyCount() + root[1].GetArrayLength() + root[2].GetProperty("a").GetRawText().Length;
    }

    public static int Node(int x)
    {
        var stream = new MemoryStream();
        var w = new Utf8JsonWriter(stream, new JsonWriterOptions { Indented = true, NewLine = "\n" });
        var array = new JsonArray { 2, JsonNode.Parse("7") };
        var opts = new JsonSerializerOptions { NumberHandling = JsonNumberHandling.WriteAsString };
        array.WriteTo(w, opts);
        w.Flush();
        return Encoding.UTF8.GetString(stream.ToArray()) == "[\n  \"2\",\n  7\n]" ? x + 5 : -1;
    }

    public static int EncodedBinary(int x)
    {
        var element = JsonDocument.Parse("\"AQIDBA==\"").RootElement;
        var reader = new Utf8JsonReader(Encoding.UTF8.GetBytes("\"QkM=\""));
        reader.Read();
        if (!element.TryGetBytesFromBase64(out var a) || !reader.TryGetBytesFromBase64(out var b)) return -100;
        return x + a.Length * b.Length + a[2] + b[1];
    }

    public static int BadBinary(int x)
    {
        var element = JsonDocument.Parse("\"?a?\"").RootElement;
        var reader = new Utf8JsonReader(Encoding.UTF8.GetBytes("\"abc\""));
        reader.Read();
        return !element.TryGetBytesFromBase64(out var a) && a == null &&
            !reader.TryGetBytesFromBase64(out var b) && b == null ? x + 5 : -3;
    }

    public static int ParseToken(int x)
    {
        var reader = new Utf8JsonReader(Encoding.UTF8.GetBytes("[1,2]"));
        if (!JsonDocument.TryParseValue(ref reader, out var doc)) return -1;
        int count = doc.RootElement.GetArrayLength();
        doc.Dispose();
        return x + (int)reader.BytesConsumed + count;
    }

    public static int PartialToken(int x)
    {
        var reader = new Utf8JsonReader(Encoding.UTF8.GetBytes("[1,"), false, default(JsonReaderState));
        return !JsonDocument.TryParseValue(ref reader, out var doc) && doc == null ? x + 3 + (int)reader.BytesConsumed : -19;
    }

    public static int ElementDate(int x)
    {
        var element = JsonDocument.Parse("\"2024-02-29T08:25:00.123456789Z\"").RootElement;
        var date = element.GetDateTime();
        var offset = element.GetDateTimeOffset();
        return element.TryGetDateTime(out var t) && element.TryGetDateTimeOffset(out var dto)
            ? x + date.Millisecond + (int)t.Kind + (int)(offset.Ticks % 1000) + dto.Day : -9;
    }

    public static int ReaderDate(int x)
    {
        var reader = new Utf8JsonReader(Encoding.UTF8.GetBytes("[\"2024-02-29\",\"2024-02-29T07:45:05+03:30\"]"));
        reader.Read();
        reader.Read();
        var date = reader.GetDateTime();
        if (!reader.TryGetDateTime(out var d)) return -3;
        reader.Read();
        var offset = reader.GetDateTimeOffset();
        return reader.TryGetDateTimeOffset(out var dto)
            ? x + date.Year + d.Day + dto.Offset.Hours + offset.Minute : 57;
    }

    public static int BadDate(int x)
    {
        var element = JsonDocument.Parse("\"2023-02-29\"").RootElement;
        if (element.TryGetDateTime(out var d) || d.Ticks != 0) return -3;
        try { return element.GetDateTime().Year; }
        catch (FormatException) { return x + 9; }
    }

    public static int Generic(int x)
    {
        var a = JsonValue.Create<int>(x);
        var b = JsonValue.Create<string>("T");
        var d = JsonValue.Create<string>(null);
        return d == null && b.GetValue<string>() == "T" ? a.GetValue<int>() + 3 : 0;
    }

    public static int SplitUtf16(int x)
    {
        var stream = new MemoryStream();
        var w = new Utf8JsonWriter(stream);
        w.WriteStringValueSegment("A\uD834".AsSpan(), false);
        int n = w.BytesPending;
        w.Flush();
        w.WriteStringValueSegment("\uDD1E".AsSpan(), true);
        w.Flush();
        return Encoding.UTF8.GetString(stream.ToArray()) == "\"A\\uD834\\uDD1E\"" ? x + n : -1;
    }

    public static int MixedSegments(int x)
    {
        var w = new Utf8JsonWriter(new MemoryStream());
        w.WriteStringValueSegment("A".AsSpan(), false);
        try { w.WriteStringValueSegment(Encoding.UTF8.GetBytes("A"), true); }
        catch (InvalidOperationException) { return x + w.BytesPending; }
        return 0;
    }

    public static int MissingRaw(int x)
    {
        var w = new Utf8JsonWriter(new MemoryStream());
        try { w.WriteRawValue((string)null); }
        catch (ArgumentNullException ex) { return ex.ParamName == "json" ? x + 11 : -1; }
        return 0;
    }

    public static int RawIndented(int x)
    {
        var stream = new MemoryStream();
        var w = new Utf8JsonWriter(stream, new JsonWriterOptions { Indented = true, NewLine = "\n" });
        w.WriteStartArray();
        w.WriteRawValue("[ 1,2 ]");
        w.WriteRawValue("  0   ");
        w.WriteNumberValue(8);
        w.WriteEndArray();
        w.Flush();
        return Encoding.UTF8.GetString(stream.ToArray()) == "[[ 1,2 ],  0   ,\n  8\n]" ? x : 0;
    }

    public static int NullableValue(int x)
    {
        var node = JsonNode.Parse("false");
        bool? b = (bool?)node;
        JsonNode converted = b;
        var value = JsonValue.Create(b);
        bool? missing = (bool?)(JsonNode)null;
        return b.HasValue && !b.Value && !missing.HasValue && !(bool)converted && !(bool)value ? x + 1 : -1;
    }

    public static int NodeDates(int x)
    {
        var local = (DateTime)JsonNode.Parse("\"2023-10-18T07:08:09.01234567Z\"");
        var offset = (DateTimeOffset)JsonNode.Parse("\"2024-02-29T22:34:02-06\"");
        return x + local.Hour + local.Millisecond + offset.Day + offset.Offset.Hours;
    }
}
