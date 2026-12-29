using System;
using System.Buffers;
using System.IO;
using System.Text.Encodings.Web;
using System.Text.Json;

public static class JsonWriterCases
{
    private static int HashSpan(ReadOnlySpan<byte> bytes, int seed)
    {
        int h = seed;
        for (int i = 0; i < bytes.Length; ++i)
            h = unchecked(h * 31 + bytes[i]);
        return h;
    }

    public static int BufferWriterBasic(int x)
    {
        var buffer = new ArrayBufferWriter<byte>();
        using (var writer = new Utf8JsonWriter(buffer))
        {
            writer.WriteStartObject();
            writer.WritePropertyName("id");
            writer.WriteNumberValue(x);
            writer.WriteNumber("big", (long)x * 1000000000L + 7L);
            writer.WriteNumber("u32", unchecked((uint)x));
            writer.WriteNumber("u64", unchecked((ulong)x) + 18000000000000000000UL);
            writer.WriteString("msg", "hello");
            writer.WriteBoolean("flag", (x & 1) == 0);
            writer.WriteNull("empty");
            writer.WriteStartArray("arr");
            writer.WriteNumberValue(1);
            writer.WriteNumberValue(9007199254740993L);
            writer.WriteNumberValue(uint.MaxValue);
            writer.WriteNumberValue(ulong.MaxValue);
            writer.WriteStringValue("item");
            writer.WriteBooleanValue(false);
            writer.WriteNullValue();
            int depth = writer.CurrentDepth;
            if (depth != 2) return -1;
            writer.WriteEndArray();
            writer.WriteEndObject();
            int pending = writer.BytesPending;
            writer.Flush();
            long committed = writer.BytesCommitted;
            if (writer.BytesPending != 0 || committed != buffer.WrittenCount || committed != pending) return -2;
        }
        return HashSpan(buffer.WrittenSpan, 17);
    }

    public static int StreamBasicAndGrowth(int x)
    {
        var stream = new MemoryStream();
        using (var writer = new Utf8JsonWriter(stream))
        {
            writer.WriteStartArray();
            for (int i = 0; i < 40; ++i)
            {
                writer.WriteStartObject();
                writer.WriteNumber("k", unchecked(x + i));
                writer.WriteString("v", "payload_growth_segment_" + (i % 5));
                writer.WriteBoolean("even", (i & 1) == 0);
                writer.WriteEndObject();
            }
            writer.WriteEndArray();
            writer.Flush();
            if (writer.BytesCommitted != stream.Length || writer.BytesPending != 0) return -1;
        }
        return HashSpan(stream.ToArray(), 29);
    }

    public static int StringEscaping(int x)
    {
        var buffer = new ArrayBufferWriter<byte>();
        using (var writer = new Utf8JsonWriter(buffer))
        {
            writer.WriteStartObject();
            writer.WriteString("ctrl", "\b\f\n\r\t\0\u0001\u001f");
            writer.WriteString("quotes", "\"\\/<>&+'`");
            writer.WriteString("uni", "caf\u00e9-\u4e2d\u6587-\ud83d\ude00");
            writer.WriteString("nilProp", (string)null);
            writer.WritePropertyName("k\"\\\n\t");
            writer.WriteStringValue(x == 0 ? null : "val\"\\\n\r\t<>");
            // Long string (> 256 chars) requiring ArrayPool<char>.Shared.Rent/Return in EscapeString
            string longPart = "ab\"cd\\ef\ngh<ij>&kl+";
            string longVal = "";
            for (int i = 0; i < 18; ++i) longVal += longPart;
            writer.WriteString("long", longVal);
            writer.WriteEndObject();
            writer.Flush();
        }
        return HashSpan(buffer.WrittenSpan, 41);
    }

    public static int IndentedAndOptions(int x)
    {
        var options = new JsonWriterOptions
        {
            Indented = true,
            IndentCharacter = (x & 1) == 0 ? ' ' : '\t',
            IndentSize = (x & 1) == 0 ? 4 : 2,
            NewLine = (x & 2) == 0 ? "\n" : "\r\n",
            MaxDepth = 12,
            Encoder = (x & 1) == 0 ? JavaScriptEncoder.Default : JavaScriptEncoder.UnsafeRelaxedJsonEscaping,
        };
        var buffer = new ArrayBufferWriter<byte>();
        using (var writer = new Utf8JsonWriter(buffer, options))
        {
            options.Indented = false; // copy semantics: writer keeps its own options snapshot
            writer.WriteStartObject();
            writer.WriteStartArray("nums");
            writer.WriteNumberValue(x);
            writer.WriteNumberValue((long)int.MinValue - 5L);
            writer.WriteEndArray();
            writer.WriteStartObject("sub");
            writer.WritePropertyName("ok");
            writer.WriteBooleanValue(true);
            writer.WriteString("html", "<a&b+c'>\u00e9");
            writer.WriteNull("nil");
            writer.WriteEndObject();
            writer.WriteEndObject();
            writer.Flush();
            if (!writer.Options.Indented || writer.Options.MaxDepth != 12) return -1;
        }
        return HashSpan(buffer.WrittenSpan, 53);
    }

    public static int SkipValidationAndDeepStack(int x)
    {
        // Deep nesting > 128 exercises BitStack.PushToArray / DoubleArray / Array.Resize<int>
        // plus GC.Collect() while the resized BitStack._array is live on the GC heap!
        var opts = new JsonWriterOptions { MaxDepth = 160 };
        var buffer = new ArrayBufferWriter<byte>();
        using (var writer = new Utf8JsonWriter(buffer, opts))
        {
            for (int i = 0; i < 140; ++i)
            {
                if ((i & 1) == 0) writer.WriteStartArray();
                else writer.WriteStartObject();
                if ((i & 1) == 1) writer.WritePropertyName("n");
            }
            if (writer.CurrentDepth != 140) return -1;
            GC.Collect();
            writer.WriteNumberValue(x);
            for (int i = 139; i >= 0; --i)
            {
                if ((i & 1) == 0) writer.WriteEndArray();
                else writer.WriteEndObject();
            }
            if (writer.CurrentDepth != 0) return -2;
            writer.Flush();
        }
        int h = HashSpan(buffer.WrittenSpan, 67);

        // SkipValidation = true allows unvalidated ordering without throwing
        var skipBuf = new ArrayBufferWriter<byte>();
        using (var sw = new Utf8JsonWriter(skipBuf, new JsonWriterOptions { SkipValidation = true }))
        {
            sw.WriteStartObject();
            sw.WriteNumberValue(x);
            sw.WriteEndObject();
            sw.Flush();
        }
        return HashSpan(skipBuf.WrittenSpan, h);
    }

    public static int SpanOverloadsAndUnsigned(int x)
    {
        var buffer = new ArrayBufferWriter<byte>();
        using (var writer = new Utf8JsonWriter(buffer))
        {
            writer.WriteStartObject();
            writer.WriteStartObject("objSpan".AsSpan());
            writer.WriteString("s1".AsSpan(), "v1<\"\\>".AsSpan());
            writer.WriteString("s2".AsSpan(), "v2\n");
            writer.WriteString("s3", "v3\t".AsSpan());
            writer.WriteNumber("i4".AsSpan(), x);
            writer.WriteNumber("u4".AsSpan(), unchecked((uint)x));
            writer.WriteNumber("i8".AsSpan(), (long)x * 13L);
            writer.WriteNumber("u8".AsSpan(), unchecked((ulong)(uint)x) * 17UL);
            writer.WriteBoolean("b".AsSpan(), x >= 0);
            writer.WriteNull("z".AsSpan());
            writer.WriteEndObject();
            writer.WriteStartArray("arrSpan".AsSpan());
            writer.WriteStringValue("elem\"+".AsSpan());
            writer.WriteEndArray();
            writer.WritePropertyName("pSpan".AsSpan());
            writer.WriteNumberValue(unchecked((uint)x));
            writer.WriteEndObject();
            writer.Flush();
        }
        return HashSpan(buffer.WrittenSpan, 79);
    }

    public static int ResetAndDisposedAndOptionsValidation(int x)
    {
        int acc = 19;
        var b1 = new ArrayBufferWriter<byte>();
        var b2 = new ArrayBufferWriter<byte>();
        var s1 = new MemoryStream();

        var writer = new Utf8JsonWriter(b1);
        writer.WriteNumberValue(999);
        writer.Reset();
        writer.WriteStringValue("after_reset");
        writer.Flush();

        writer.Reset(b2);
        writer.WriteStartArray();
        writer.WriteNumberValue(x);
        writer.WriteEndArray();
        writer.Flush();

        writer.Reset(s1);
        writer.WriteBooleanValue((x & 1) == 0);
        writer.Dispose();
        writer.Dispose(); // idempotent double Dispose

        try { writer.Flush(); return -1; }
        catch (ObjectDisposedException) { acc = unchecked(acc * 31 + 1); }

        try { writer.Reset(); return -2; }
        catch (ObjectDisposedException) { acc = unchecked(acc * 31 + 2); }

        var opts = new JsonWriterOptions();
        try { opts.IndentSize = 128; return -3; }
        catch (ArgumentOutOfRangeException e) { acc = unchecked(acc * 31 + e.ParamName.Length + opts.IndentSize); }

        try { opts.IndentCharacter = 'x'; return -4; }
        catch (ArgumentOutOfRangeException e) { acc = unchecked(acc * 31 + e.ParamName.Length + opts.IndentCharacter); }

        try { opts.MaxDepth = -1; return -5; }
        catch (ArgumentOutOfRangeException e) { acc = unchecked(acc * 31 + e.ParamName.Length); }

        try { opts.NewLine = "\r"; return -6; }
        catch (ArgumentOutOfRangeException e) { acc = unchecked(acc * 31 + e.ParamName.Length); }

        try { opts.NewLine = null; return -7; }
        catch (ArgumentNullException e) { acc = unchecked(acc * 31 + e.ParamName.Length); }

        try { var _ = new Utf8JsonWriter((Stream)null); return -8; }
        catch (ArgumentNullException e) { acc = unchecked(acc * 31 + e.ParamName.Length); }

        acc = HashSpan(b1.WrittenSpan, acc);
        acc = HashSpan(b2.WrittenSpan, acc);
        return HashSpan(s1.ToArray(), acc);
    }

    public static int InvalidStateAndRecovery(int x)
    {
        int acc = 11;
        // 1. Value inside Object without property name -> InvalidOperationException
        var b1 = new ArrayBufferWriter<byte>();
        var w1 = new Utf8JsonWriter(b1);
        w1.WriteStartObject();
        try
        {
            w1.WriteNumberValue(x);
            return -1;
        }
        catch (InvalidOperationException e)
        {
            if (e.Source != "System.Text.Json.Rethrowable") return -10;
            acc = unchecked(acc * 31 + e.Message.Length + w1.CurrentDepth);
        }

        // 2. PropertyName inside Array -> InvalidOperationException
        var b2 = new ArrayBufferWriter<byte>();
        var w2 = new Utf8JsonWriter(b2);
        w2.WriteStartArray();
        try
        {
            w2.WritePropertyName("bad");
            return -2;
        }
        catch (InvalidOperationException e)
        {
            acc = unchecked(acc * 31 + e.Message.Length + w2.CurrentDepth);
        }

        // 3. Mismatched WriteEndArray inside Object -> InvalidOperationException
        var b3 = new ArrayBufferWriter<byte>();
        var w3 = new Utf8JsonWriter(b3);
        w3.WriteStartObject();
        try
        {
            w3.WriteEndArray();
            return -3;
        }
        catch (InvalidOperationException e)
        {
            acc = unchecked(acc * 31 + e.Message.Length);
        }

        // 4. MaxDepth exceeded -> InvalidOperationException
        var b4 = new ArrayBufferWriter<byte>();
        var w4 = new Utf8JsonWriter(b4, new JsonWriterOptions { MaxDepth = 2 });
        w4.WriteStartArray();
        w4.WriteStartArray();
        try
        {
            w4.WriteStartArray();
            return -4;
        }
        catch (InvalidOperationException e)
        {
            acc = unchecked(acc * 31 + e.Message.Length + w4.CurrentDepth);
        }

        // 5. Null bufferWriter -> ArgumentNullException
        try
        {
            var _ = new Utf8JsonWriter((IBufferWriter<byte>)null);
            return -5;
        }
        catch (ArgumentNullException e)
        {
            if (e.ParamName != "bufferWriter") return -6;
            acc = unchecked(acc * 31 + e.ParamName.Length);
        }

        // 6. Null propertyName -> ArgumentNullException
        var b6 = new ArrayBufferWriter<byte>();
        var w6 = new Utf8JsonWriter(b6);
        w6.WriteStartObject();
        try
        {
            w6.WriteNull((string)null);
            return -7;
        }
        catch (ArgumentNullException e)
        {
            if (e.ParamName != "propertyName") return -8;
            acc = unchecked(acc * 31 + e.ParamName.Length);
        }

        // 7. Lone UTF-16 surrogate replacement (\uFFFD) via JavaScriptEncoder.Default
        var b7 = new ArrayBufferWriter<byte>();
        using (var w7 = new Utf8JsonWriter(b7))
        {
            w7.WriteStringValue("\uD800");
            w7.Flush();
        }
        acc = HashSpan(b7.WrittenSpan, acc);

        // 8. Recovery: valid writer after all exceptions
        var ok = new ArrayBufferWriter<byte>();
        using (var w5 = new Utf8JsonWriter(ok))
        {
            w5.WriteStartObject();
            w5.WriteNumber("ok", x);
            w5.WriteEndObject();
            w5.Flush();
        }
        return HashSpan(ok.WrittenSpan, acc);
    }

    public static int GcRootingAcrossFlushes(int x)
    {
        var buffer = new ArrayBufferWriter<byte>(16);
        var stream = new MemoryStream();
        var w1 = new Utf8JsonWriter(buffer);
        var w2 = new Utf8JsonWriter(stream);
        w1.WriteStartArray();
        w2.WriteStartObject();
        for (int i = 0; i < 12; ++i)
        {
            w1.WriteStringValue("gc_item_" + i + "_" + x);
            w2.WriteNumber("n" + i, unchecked(x + i));
            if ((i & 3) == 3)
            {
                w1.Flush();
                w2.Flush();
                GC.Collect();
            }
        }
        w1.WriteEndArray();
        w2.WriteEndObject();
        w1.Flush();
        w2.Flush();
        w1.Dispose();
        w2.Dispose();
        int h = HashSpan(buffer.WrittenSpan, 73);
        return HashSpan(stream.ToArray(), h);
    }
}
