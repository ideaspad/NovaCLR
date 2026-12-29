using System;
using System.IO;
using System.Text.Json;

public static class Json32Cases
{
    private static int CheckBytes(byte[] bytes, int x)
    {
        for (int i = 0; i < bytes.Length; ++i)
            x = unchecked(x * 31 + bytes[i]);
        return x;
    }

    public static int MixedDocument(int x)
    {
        var output = new MemoryStream();
        var writer = new Utf8JsonWriter(output);
        writer.WriteStartObject();
        writer.WriteNumber("i", x);
        writer.WriteBoolean("ok", x > 0);
        writer.WriteString("escaped", "\n\r\t\f\b\0\"<>'&+\u0060\\é🌍");
        writer.WriteNull("missing");
        writer.WriteStartArray("nested");
        writer.WriteStartObject();
        writer.WritePropertyName("value");
        writer.WriteStringValue((string)null);
        writer.WriteEndObject();
        writer.WriteBooleanValue(true);
        writer.WriteNullValue();
        writer.WriteNumberValue(x);
        writer.WriteStringValue("hi");
        int depth = writer.CurrentDepth;
        writer.WriteEndArray();
        writer.WriteEndObject();
        int pending = writer.BytesPending;
        writer.Flush();
        int committed = (int)writer.BytesCommitted;
        writer.Dispose();
        return CheckBytes(output.ToArray(), depth + pending * 3 + committed * 5);
    }

    public static int OptionsCopy(int x)
    {
        var options = new JsonWriterOptions();
        options.Indented = true;
        options.IndentSize = 3;
        options.IndentCharacter = '\t';
        options.NewLine = "\n";
        options.MaxDepth = 9;
        options.SkipValidation = true;
        var output = new MemoryStream();
        var writer = new Utf8JsonWriter(output, options);
        options.IndentSize = 1;
        var actual = writer.Options;
        writer.WriteStartArray();
        writer.WriteCommentValue("first");
        writer.WriteStartObject();
        writer.WriteString("property", "data");
        writer.WriteEndObject();
        writer.WriteNumberValue(x);
        writer.WriteEndArray();
        writer.Dispose();
        int settings = actual.IndentCharacter + actual.IndentSize * 10 + actual.MaxDepth;
        if (actual.Indented && actual.SkipValidation) settings += actual.NewLine.Length;
        return CheckBytes(output.ToArray(), settings);
    }

    public static int ResetDestination(int x)
    {
        var a = new MemoryStream();
        var b = new MemoryStream();
        var writer = new Utf8JsonWriter(a);
        writer.WriteNumberValue(123);
        writer.Reset();
        writer.WriteStringValue("first");
        writer.Flush();
        writer.Reset(b);
        writer.WriteNumberValue(x);
        writer.Dispose();
        writer.Dispose();
        return CheckBytes(a.ToArray(), CheckBytes(b.ToArray(), x));
    }

    public static int EncodedProperties(int x)
    {
        var name = JsonEncodedText.Encode("a+");
        var value = JsonEncodedText.Encode("a+".AsSpan());
        var utf = JsonEncodedText.Encode("a+"u8);
        int code = name.Value.Length;
        if (name.Equals(value) && value.Equals(utf)) code += value.ToString().Length;
        var output = new MemoryStream();
        var writer = new Utf8JsonWriter(output);
        writer.WriteStartObject();
        writer.WriteStartArray(name);
        writer.WriteStringValue(utf);
        writer.WriteEndArray();
        writer.WriteString(name, value);
        writer.WriteBoolean(name, false);
        writer.WriteNumber(name, x);
        writer.WriteNull(name);
        writer.WritePropertyName(name);
        writer.WriteNumberValue(1);
        writer.WriteStartObject(name);
        writer.WriteEndObject();
        writer.WriteEndObject();
        writer.Dispose();
        return CheckBytes(output.ToArray(), code);
    }

    public static int InvalidState(int x)
    {
        var writer = new Utf8JsonWriter(new MemoryStream());
        writer.WriteStartObject();
        try { writer.WriteNumberValue(x); }
        catch (InvalidOperationException) { return writer.CurrentDepth; }
        return 0;
    }

    public static int DepthLimit(int x)
    {
        var options = new JsonWriterOptions { MaxDepth = 1 };
        var writer = new Utf8JsonWriter(new MemoryStream(), options);
        writer.WriteStartArray();
        try { writer.WriteStartArray(); }
        catch (InvalidOperationException) { return writer.BytesPending; }
        return 0;
    }

    public static int DisposeSlot(int x)
    {
        var output = new MemoryStream();
        using (var writer = new Utf8JsonWriter(output))
            writer.WriteNumberValue(x);
        return CheckBytes(output.ToArray(), x);
    }

    public static int StringKeys(int x)
    {
        var output = new MemoryStream();
        var writer = new Utf8JsonWriter(output);
        var key = "s";
        writer.WriteStartObject();
        writer.WriteStartObject(key);
        writer.WriteBoolean(key, x == 0);
        writer.WriteNull(key);
        writer.WriteNumber(key, x);
        writer.WriteNumber(key, unchecked((uint)x));
        writer.WriteNumber(key, (long)x);
        writer.WriteNumber(key, unchecked((ulong)x));
        writer.WriteNumber(key, -1.25f);
        writer.WriteNumber(key, 2.25e-07);
        writer.WriteNumber(key, -2.250m);
        writer.WriteString(key, "line\n");
        writer.WriteString(key, "chars+".AsSpan());
        writer.WriteString(key, "π🦊"u8);
        writer.WriteString(key, JsonEncodedText.Encode("✓"));
        writer.WriteString(key, new Guid("00112233-4455-6677-8899-aabbccddeeff"));
        writer.WriteString(key, new DateTime(2024, 1, 2, 3, 4, 5, DateTimeKind.Utc));
        writer.WriteString(key, new DateTimeOffset(2024, 1, 2, 3, 4, 5, TimeSpan.FromHours(2)));
        writer.WriteBase64String(key, "abcde"u8);
        writer.WriteEndObject();
        writer.WritePropertyName(key);
        writer.WriteBooleanValue(false);
        writer.WriteStartArray(key);
        writer.WriteEndArray();
        writer.WriteEndObject();
        writer.Dispose();
        return CheckBytes(output.ToArray(), x);
    }

    public static int ValueTokens(int x)
    {
        var output = new MemoryStream();
        var writer = new Utf8JsonWriter(output);
        writer.WriteStartArray();
        writer.WriteCommentValue("note 🌞".AsSpan());
        writer.WriteNumberValue(x);
        writer.WriteNumberValue(unchecked((uint)x));
        writer.WriteNumberValue((long)x);
        writer.WriteNumberValue(unchecked((ulong)x));
        writer.WriteNumberValue(-1.25f);
        writer.WriteNumberValue(2.25e-07);
        writer.WriteNumberValue(-2.250m);
        writer.WriteStringValue("line\n");
        writer.WriteStringValue("chars+".AsSpan());
        writer.WriteStringValue("π🦊"u8);
        writer.WriteStringValue(JsonEncodedText.Encode("✓"));
        writer.WriteStringValue(new Guid("00112233-4455-6677-8899-aabbccddeeff"));
        writer.WriteStringValue(new DateTime(2024, 1, 2, 3, 4, 5, DateTimeKind.Utc));
        writer.WriteStringValue(new DateTimeOffset(2024, 1, 2, 3, 4, 5, TimeSpan.FromHours(2)));
        writer.WriteCommentValue("note π"u8);
        writer.WriteBase64StringValue("abcde"u8);
        writer.WriteEndArray();
        writer.Dispose();
        return CheckBytes(output.ToArray(), x);
    }

    public static int CharsKeys(int x)
    {
        var output = new MemoryStream();
        var writer = new Utf8JsonWriter(output);
        var key = "a".AsSpan();
        writer.WriteStartObject();
        writer.WriteStartObject(key);
        writer.WriteBoolean(key, x == 0);
        writer.WriteNull(key);
        writer.WriteNumber(key, x);
        writer.WriteNumber(key, unchecked((uint)x));
        writer.WriteNumber(key, (long)x);
        writer.WriteNumber(key, unchecked((ulong)x));
        writer.WriteNumber(key, -1.25f);
        writer.WriteNumber(key, 2.25e-07);
        writer.WriteNumber(key, -2.250m);
        writer.WriteString(key, "line\n");
        writer.WriteString(key, "chars+".AsSpan());
        writer.WriteString(key, "π🦊"u8);
        writer.WriteString(key, JsonEncodedText.Encode("✓"));
        writer.WriteString(key, new Guid("00112233-4455-6677-8899-aabbccddeeff"));
        writer.WriteString(key, new DateTime(2024, 1, 2, 3, 4, 5, DateTimeKind.Utc));
        writer.WriteString(key, new DateTimeOffset(2024, 1, 2, 3, 4, 5, TimeSpan.FromHours(2)));
        writer.WriteBase64String(key, "abcde"u8);
        writer.WriteEndObject();
        writer.WritePropertyName(key);
        writer.WriteBooleanValue(false);
        writer.WriteStartArray(key);
        writer.WriteEndArray();
        writer.WriteEndObject();
        writer.Dispose();
        return CheckBytes(output.ToArray(), x);
    }

    public static int Utf8Keys(int x)
    {
        var output = new MemoryStream();
        var writer = new Utf8JsonWriter(output);
        var key = "π"u8;
        writer.WriteStartObject();
        writer.WriteStartObject(key);
        writer.WriteBoolean(key, x == 0);
        writer.WriteNull(key);
        writer.WriteNumber(key, x);
        writer.WriteNumber(key, unchecked((uint)x));
        writer.WriteNumber(key, (long)x);
        writer.WriteNumber(key, unchecked((ulong)x));
        writer.WriteNumber(key, -1.25f);
        writer.WriteNumber(key, 2.25e-07);
        writer.WriteNumber(key, -2.250m);
        writer.WriteString(key, "line\n");
        writer.WriteString(key, "chars+".AsSpan());
        writer.WriteString(key, "π🦊"u8);
        writer.WriteString(key, JsonEncodedText.Encode("✓"));
        writer.WriteString(key, new Guid("00112233-4455-6677-8899-aabbccddeeff"));
        writer.WriteString(key, new DateTime(2024, 1, 2, 3, 4, 5, DateTimeKind.Utc));
        writer.WriteString(key, new DateTimeOffset(2024, 1, 2, 3, 4, 5, TimeSpan.FromHours(2)));
        writer.WriteBase64String(key, "abcde"u8);
        writer.WriteEndObject();
        writer.WritePropertyName(key);
        writer.WriteBooleanValue(false);
        writer.WriteStartArray(key);
        writer.WriteEndArray();
        writer.WriteEndObject();
        writer.Dispose();
        return CheckBytes(output.ToArray(), x);
    }

    public static int EncodedKeys(int x)
    {
        var output = new MemoryStream();
        var writer = new Utf8JsonWriter(output);
        var key = JsonEncodedText.Encode("name&");
        writer.WriteStartObject();
        writer.WriteStartObject(key);
        writer.WriteBoolean(key, x == 0);
        writer.WriteNull(key);
        writer.WriteNumber(key, x);
        writer.WriteNumber(key, unchecked((uint)x));
        writer.WriteNumber(key, (long)x);
        writer.WriteNumber(key, unchecked((ulong)x));
        writer.WriteNumber(key, -1.25f);
        writer.WriteNumber(key, 2.25e-07);
        writer.WriteNumber(key, -2.250m);
        writer.WriteString(key, "line\n");
        writer.WriteString(key, "chars+".AsSpan());
        writer.WriteString(key, "π🦊"u8);
        writer.WriteString(key, JsonEncodedText.Encode("✓"));
        writer.WriteString(key, new Guid("00112233-4455-6677-8899-aabbccddeeff"));
        writer.WriteString(key, new DateTime(2024, 1, 2, 3, 4, 5, DateTimeKind.Utc));
        writer.WriteString(key, new DateTimeOffset(2024, 1, 2, 3, 4, 5, TimeSpan.FromHours(2)));
        writer.WriteBase64String(key, "abcde"u8);
        writer.WriteEndObject();
        writer.WritePropertyName(key);
        writer.WriteBooleanValue(false);
        writer.WriteStartArray(key);
        writer.WriteEndArray();
        writer.WriteEndObject();
        writer.Dispose();
        return CheckBytes(output.ToArray(), x);
    }

    public static int RejectIndent(int x)
    {
        var options = new JsonWriterOptions();
        try { options.IndentSize = 128; }
        catch (ArgumentOutOfRangeException e) { return e.ParamName.Length + options.IndentSize; }
        return 0;
    }

    public static int RejectNonFinite(int x)
    {
        var writer = new Utf8JsonWriter(new MemoryStream());
        try { writer.WriteNumberValue(double.PositiveInfinity); }
        catch (ArgumentException) { return x + writer.BytesPending; }
        return 0;
    }

    public static int RejectNullProperty(int x)
    {
        var writer = new Utf8JsonWriter(new MemoryStream());
        writer.WriteStartObject();
        try { writer.WriteNull((string)null); }
        catch (ArgumentNullException e) { return e.ParamName.Length; }
        return 0;
    }

    public static int RejectDisposed(int x)
    {
        var writer = new Utf8JsonWriter(new MemoryStream());
        writer.Dispose();
        try { writer.Flush(); }
        catch (ObjectDisposedException) { return x; }
        return 11;
    }
}
