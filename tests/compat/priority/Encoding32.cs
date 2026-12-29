using System;
using System.Text;

internal sealed class DirectASCIIEncoding : ASCIIEncoding
{
    internal DirectASCIIEncoding(int x) { }

    public int Roundtrip(string text)
    {
        char[] units = text.ToCharArray();
        byte[] bytes = new byte[80];
        char[] output = new char[40];
        int h = base.GetByteCount(text);
        h = Encoding32Cases.Mix(h, base.GetByteCount(units, 0, units.Length));
        h = Encoding32Cases.Mix(h, base.GetMaxByteCount(units.Length));
        int n = base.GetBytes(text, 0, text.Length, bytes, 1);
        h = Encoding32Cases.Mix(h, n);
        h = Encoding32Cases.Mix(h, base.GetBytes(units, 0, units.Length, bytes, 1));
        for (int i = 0; i < n; ++i) h = Encoding32Cases.Mix(h, bytes[i + 1]);
        h = Encoding32Cases.Mix(h, base.GetCharCount(bytes, 1, n));
        h = Encoding32Cases.Mix(h, base.GetMaxCharCount(n));
        int count = base.GetChars(bytes, 1, n, output, 1);
        string decoded = base.GetString(bytes, 1, n);
        for (int i = 0; i < count; ++i) h = Encoding32Cases.Mix(h, output[1 + i] + decoded[i]);
        h = Encoding32Cases.Mix(h, base.IsSingleByte ? 3 : 7);
        h = Encoding32Cases.Mix(h, base.GetByteCount(text.AsSpan()));
        h = Encoding32Cases.Mix(h, base.GetBytes(text.AsSpan(), bytes.AsSpan(1)));
        h = Encoding32Cases.Mix(h, base.GetCharCount(bytes.AsSpan(1, n)));
        h = Encoding32Cases.Mix(h, base.GetChars(bytes.AsSpan(1, n), output.AsSpan(1)));
        if (base.TryGetBytes(text.AsSpan(), bytes.AsSpan(1), out int produced))
            h = Encoding32Cases.Mix(h, produced);
        if (base.TryGetChars(bytes.AsSpan(1, n), output.AsSpan(1), out int made))
            h = Encoding32Cases.Mix(h, made);
        return h;
    }

    public int Streaming(string text)
    {
        Encoder encoder = base.GetEncoder();
        Decoder decoder = base.GetDecoder();
        byte[] data = new byte[80];
        int n = encoder.GetBytes(text.AsSpan(), data.AsSpan(), true);
        return Encoding32Cases.Mix(n, decoder.GetCharCount(data, 0, n, true));
    }
}

internal sealed class DirectUTF8Encoding : UTF8Encoding
{
    internal DirectUTF8Encoding(int x) : base(x > 0, false) { }

    public int Roundtrip(string text)
    {
        char[] units = text.ToCharArray();
        byte[] bytes = new byte[80];
        char[] output = new char[40];
        int h = base.GetByteCount(text);
        h = Encoding32Cases.Mix(h, base.GetByteCount(units, 0, units.Length));
        h = Encoding32Cases.Mix(h, base.GetMaxByteCount(units.Length));
        int n = base.GetBytes(text, 0, text.Length, bytes, 1);
        h = Encoding32Cases.Mix(h, n);
        h = Encoding32Cases.Mix(h, base.GetBytes(units, 0, units.Length, bytes, 1));
        for (int i = 0; i < n; ++i) h = Encoding32Cases.Mix(h, bytes[i + 1]);
        h = Encoding32Cases.Mix(h, base.GetCharCount(bytes, 1, n));
        h = Encoding32Cases.Mix(h, base.GetMaxCharCount(n));
        int count = base.GetChars(bytes, 1, n, output, 1);
        string decoded = base.GetString(bytes, 1, n);
        for (int i = 0; i < count; ++i) h = Encoding32Cases.Mix(h, output[1 + i] + decoded[i]);
        h = Encoding32Cases.Mix(h, base.Preamble.Length);
        byte[] mark = base.GetPreamble();
        for (int i = 0; i < mark.Length; ++i) h = Encoding32Cases.Mix(h, mark[i]);
        h = Encoding32Cases.Mix(h, base.GetByteCount(text.AsSpan()));
        h = Encoding32Cases.Mix(h, base.GetBytes(text.AsSpan(), bytes.AsSpan(1)));
        h = Encoding32Cases.Mix(h, base.GetCharCount(bytes.AsSpan(1, n)));
        h = Encoding32Cases.Mix(h, base.GetChars(bytes.AsSpan(1, n), output.AsSpan(1)));
        if (base.TryGetBytes(text.AsSpan(), bytes.AsSpan(1), out int produced))
            h = Encoding32Cases.Mix(h, produced);
        if (base.TryGetChars(bytes.AsSpan(1, n), output.AsSpan(1), out int made))
            h = Encoding32Cases.Mix(h, made);
        return h;
    }

    public int Streaming(string text)
    {
        Encoder encoder = base.GetEncoder();
        Decoder decoder = base.GetDecoder();
        byte[] data = new byte[80];
        int n = encoder.GetBytes(text.AsSpan(), data.AsSpan(), true);
        return Encoding32Cases.Mix(n, decoder.GetCharCount(data, 0, n, true));
    }
}

internal sealed class DirectUnicodeEncoding : UnicodeEncoding
{
    internal DirectUnicodeEncoding(int x) : base(x < 0, x != 0, false) { }

    public int Roundtrip(string text)
    {
        char[] units = text.ToCharArray();
        byte[] bytes = new byte[80];
        char[] output = new char[40];
        int h = base.GetByteCount(text);
        h = Encoding32Cases.Mix(h, base.GetByteCount(units, 0, units.Length));
        h = Encoding32Cases.Mix(h, base.GetMaxByteCount(units.Length));
        int n = base.GetBytes(text, 0, text.Length, bytes, 1);
        h = Encoding32Cases.Mix(h, n);
        h = Encoding32Cases.Mix(h, base.GetBytes(units, 0, units.Length, bytes, 1));
        for (int i = 0; i < n; ++i) h = Encoding32Cases.Mix(h, bytes[i + 1]);
        h = Encoding32Cases.Mix(h, base.GetCharCount(bytes, 1, n));
        h = Encoding32Cases.Mix(h, base.GetMaxCharCount(n));
        int count = base.GetChars(bytes, 1, n, output, 1);
        string decoded = base.GetString(bytes, 1, n);
        for (int i = 0; i < count; ++i) h = Encoding32Cases.Mix(h, output[1 + i] + decoded[i]);
        h = Encoding32Cases.Mix(h, base.Preamble.Length);
        byte[] mark = base.GetPreamble();
        for (int i = 0; i < mark.Length; ++i) h = Encoding32Cases.Mix(h, mark[i]);
        return h;
    }

    public int Streaming(string text)
    {
        Encoder encoder = base.GetEncoder();
        Decoder decoder = base.GetDecoder();
        byte[] data = new byte[80];
        int n = encoder.GetBytes(text.AsSpan(), data.AsSpan(), true);
        return Encoding32Cases.Mix(n, decoder.GetCharCount(data, 0, n, true));
    }
}

public static class Encoding32Cases
{
    internal static int Mix(int h, int item) => unchecked(h * 31 + item);
    private static string Text(int x) => x == 0 ? "" : x == 1 ? "hello" :
        x == -1 ? "A\ud800Z" : x < 0 ? "a\U0001f605é" : "a\0\ufffd\udfff";

    public static int ASCIIEncodingDirect(int x) => new DirectASCIIEncoding(x).Roundtrip(Text(x));
    public static int ASCIIEncodingStream(int x) => new DirectASCIIEncoding(x).Streaming(Text(x));
    public static int UTF8EncodingDirect(int x) => new DirectUTF8Encoding(x).Roundtrip(Text(x));
    public static int UTF8EncodingStream(int x) => new DirectUTF8Encoding(x).Streaming(Text(x));
    public static int UnicodeEncodingDirect(int x) => new DirectUnicodeEncoding(x).Roundtrip(Text(x));
    public static int UnicodeEncodingStream(int x) => new DirectUnicodeEncoding(x).Streaming(Text(x));

    private static int Page(int x) => x == 0 ? 65001 : x == 1 ? 1200 : x == -1 ? 1201 : x < 0 ? 12000 : 12001;

    public static int ConfiguredUnicode(int x)
    {
        Encoding e = Encoding.GetEncoding(Page(x), EncoderFallback.ReplacementFallback,
            DecoderFallback.ReplacementFallback);
        byte[] encoded = e.GetBytes("A\uD800\uFFFD\uDC00!");
        int h = 17;
        for (int i = 0; i < encoded.Length; ++i) h = Mix(h, encoded[i]);
        string back = e.GetString(encoded);
        for (int i = 0; i < back.Length; ++i) h = Mix(h, back[i]);
        byte[] malformed = new byte[5];
        malformed[0] = 0xfd;
        malformed[1] = 0xff;
        malformed[2] = 0xff;
        malformed[3] = 0xff;
        malformed[4] = 0xfe;
        string text = e.GetString(malformed);
        for (int i = 0; i < text.Length; ++i) h = Mix(h, text[i]);
        return h;
    }

    public static int DifferentPolicies(int x)
    {
        Encoding e = Encoding.GetEncoding(Page(x), EncoderFallback.ExceptionFallback,
            DecoderFallback.ReplacementFallback);
        byte[] invalid = new byte[1];
        invalid[0] = 0xff;
        int h = e.GetString(invalid)[0];
        try { h += e.GetByteCount("A\uD800"); }
        catch (EncoderFallbackException) { h += 11; }
        Encoding d = Encoding.GetEncoding(e.WebName, EncoderFallback.ReplacementFallback,
            DecoderFallback.ExceptionFallback);
        h = Mix(h, d.GetByteCount("A\uD800"));
        try { h += d.GetCharCount(invalid); }
        catch (DecoderFallbackException) { h += 17; }
        return h;
    }

    public static int ExplicitStream(int x)
    {
        Encoding codec = Encoding.GetEncoding(Page(x), EncoderFallback.ReplacementFallback,
            DecoderFallback.ReplacementFallback);
        Encoder encoder = codec.GetEncoder();
        Decoder decoder = codec.GetDecoder();
        byte[] bytes = new byte[48];
        char[] chars = new char[20];
        int n = encoder.GetBytes("X\ud83d".AsSpan(), bytes.AsSpan(), false);
        int h = Mix(n, encoder.GetByteCount("\ude05\ufffd\ud800!".AsSpan(), true));
        int m = encoder.GetBytes("\ude05\ufffd\ud800!".AsSpan(), bytes.AsSpan(n), true);
        for (int i = 0; i < n + m; ++i) h = Mix(h, bytes[i]);
        int first = decoder.GetChars(bytes, 0, 3, chars, 0, false);
        h = Mix(h, decoder.GetCharCount(bytes, 3, n + m - 3, true));
        int last = decoder.GetChars(bytes, 3, n + m - 3, chars, first, true);
        for (int i = 0; i < first + last; ++i) h = Mix(h, chars[i]);
        return h;
    }

    public static int Utf32Convert(int x)
    {
        Encoding codec = new UTF32Encoding(x < 0, false, false);
        byte[] bytes = new byte[18];
        char[] dest = new char[10];
        Encoder encoder = codec.GetEncoder();
        Decoder decoder = codec.GetDecoder();
        string input = "A\U0001F605ß";
        int limit = x == 0 ? 4 : x == 1 ? 6 : x == -1 ? 8 : 12;
        encoder.Convert(input.AsSpan(), bytes.AsSpan(1, limit), true, out int r, out int w, out bool complete);
        int h = Mix(r, w) + (complete ? 3 : 5);
        encoder.Convert(input.AsSpan(r), bytes.AsSpan(1 + w), true, out int read, out int written, out bool done);
        h = Mix(h, Mix(read, written)) + (done ? 7 : 11);
        decoder.Convert(bytes, 1, w + written, dest, 1, 2, true, out int head, out int made, out bool all);
        h = Mix(h, Mix(head, made)) + (all ? 13 : 17);
        int tail = decoder.GetChars(bytes, 1 + head, w + written - head, dest, 1 + made, true);
        for (int i = 0; i < made + tail; ++i) h = Mix(h, dest[i + 1]);
        return h;
    }

    public static int Utf32Fault(int x)
    {
        Decoder decoder = new UTF32Encoding(x < 0, false, true).GetDecoder();
        byte[] bad = new byte[4];
        for (int i = 0; i < 4; ++i) bad[i] = 255;
        char[] dest = new char[4];
        int split = x == 0 ? 0 : x == 1 ? 1 : x == -1 ? 2 : 3;
        int h = decoder.GetChars(bad, 0, split, dest, 0, false);
        try { h += decoder.GetChars(bad, split, 4 - split, dest, 0, true); }
        catch (DecoderFallbackException ex)
        {
            h = Mix(h, ex.Index);
            h = Mix(h, ex.BytesUnknown.Length);
            h = Mix(h, ex.BytesUnknown[0]);
        }
        decoder.Reset();
        return Mix(h, decoder.GetCharCount(bad, 0, 3, false));
    }

    public static int Utf32SplitEveryByte(int x)
    {
        Encoding codec = new UTF32Encoding(x < 0, false);
        Decoder decoder = codec.GetDecoder();
        byte[] bytes = codec.GetBytes("A\uFFFD\U0001F605");
        char[] chars = new char[16];
        int h = 3;
        int total = 0;
        int drop = x == 0 ? 0 : x == -1 ? 1 : x == 1 ? 2 : 3;
        for (int i = 0; i < bytes.Length - drop; ++i)
        {
            int count = decoder.GetCharCount(bytes.AsSpan(i, 1), false);
            decoder.Convert(bytes.AsSpan(i, 1), chars.AsSpan(total), false, out int used,
                out int made, out bool done);
            total += made;
            h = Mix(h, Mix(count, used) + made + (done ? 17 : 9));
        }
        h = Mix(h, decoder.GetCharCount(bytes.AsSpan(0, 0), true));
        total += decoder.GetChars(bytes.AsSpan(0, 0), chars.AsSpan(total), true);
        for (int i = 0; i < total; ++i) h = Mix(h, chars[i]);
        return h;
    }

    public static int Utf32ResetAndFallback(int x)
    {
        Encoding codec = new UTF32Encoding(x > 0, false, false);
        Encoder encoder = codec.GetEncoder();
        Decoder decoder = codec.GetDecoder();
        byte[] target = new byte[48];
        char[] output = new char[16];
        int h = encoder.GetBytes("\uD800".AsSpan(), target.AsSpan(), false);
        encoder.Reset();
        encoder.Fallback = new EncoderReplacementFallback("!");
        int n = encoder.GetBytes("\uDC00\U0001F605".AsSpan(), target.AsSpan(), true);
        for (int i = 0; i < n; ++i) h = Mix(h, target[i]);
        h = Mix(h, decoder.GetChars(target, 1, 2, output, 0, false));
        decoder.Reset();
        decoder.Fallback = new DecoderReplacementFallback("X");
        int m = decoder.GetChars(target, 0, n - 1, output, 1, true);
        for (int i = 0; i < m; ++i) h = Mix(h, output[i + 1]);
        return h;
    }

    public static int Utf32CapacityAndFault(int x)
    {
        UTF32Encoding codec = new UTF32Encoding(x > 0, false, true);
        byte[] target = new byte[8];
        char[] output = new char[8];
        int h = 3;
        try { h += codec.GetEncoder().GetBytes("A".AsSpan(), target.AsSpan(1, 3), true); }
        catch (ArgumentException) { h += 5; }
        byte[] pair = codec.GetBytes("\U0001F605");
        try { h += codec.GetDecoder().GetChars(pair.AsSpan(), output.AsSpan(1, 1), true); }
        catch (ArgumentException) { h += 7; }
        Encoder encoder = codec.GetEncoder();
        int n = encoder.GetBytes("A\uD800".AsSpan(), target.AsSpan(), false);
        try { h += encoder.GetBytes("B".AsSpan(), target.AsSpan(n), true); }
        catch (EncoderFallbackException ex)
        {
            h = Mix(h, ex.Index);
            h = Mix(h, ex.CharUnknown);
        }
        return h;
    }

    public static int StrictUnits(int x)
    {
        Encoding codec = Encoding.GetEncoding(Page(x), EncoderFallback.ExceptionFallback,
            DecoderFallback.ExceptionFallback);
        int h = 11;
        string source = "A\u03B1\uD800z";
        try { h = codec.GetByteCount(source); }
        catch (EncoderFallbackException ex)
        {
            h = Mix(h, ex.Index);
            h = Mix(h, ex.CharUnknown);
            if (ex.IsUnknownSurrogate()) h += 13;
        }
        try { h = codec.GetBytes(source, 1, 3, new byte[20], 0); }
        catch (EncoderFallbackException ex)
        {
            h = Mix(h, ex.Index);
            h = Mix(h, ex.CharUnknown);
        }
        return h;
    }

    public static int StrictBytes(int x)
    {
        Encoding codec = Encoding.GetEncoding(Page(x), EncoderFallback.ExceptionFallback,
            DecoderFallback.ExceptionFallback);
        byte[] raw = new byte[13];
        int n = codec.GetBytes("z", 0, 1, raw, 1);
        int bad = x == 0 ? 2 : x == 1 || x == -1 ? 1 : 3;
        for (int i = 0; i < bad; ++i) raw[1 + n + i] = (byte)(i == 0 ? 0xE1 : 0x88);
        int h = 11;
        try { h = codec.GetString(raw, 1, n + bad).Length; }
        catch (DecoderFallbackException ex)
        {
            h = Mix(h, ex.Index);
            for (int i = 0; i < ex.BytesUnknown.Length; ++i) h = Mix(h, ex.BytesUnknown[i]);
        }
        try { h = codec.GetCharCount(raw, 1, n + bad); }
        catch (DecoderFallbackException ex)
        {
            h = Mix(h, ex.Index);
            h = Mix(h, ex.BytesUnknown.Length);
        }
        return h;
    }

    public static int StrictSingleByte(int x)
    {
        Encoding codec = Encoding.GetEncoding(x > 0 ? 20127 : 28591, EncoderFallback.ExceptionFallback,
            DecoderFallback.ExceptionFallback);
        int h = 23;
        try { h = codec.GetBytes(x == 0 ? "Q\uDC01" : "Q\U0001F605!").Length; }
        catch (EncoderFallbackException ex)
        {
            h = Mix(h, ex.Index);
            h = Mix(h, ex.CharUnknown);
            h = Mix(h, ex.CharUnknownHigh);
            h = Mix(h, ex.CharUnknownLow);
            if (ex.IsUnknownSurrogate()) h += 101;
        }
        if (x > 0)
        {
            byte[] invalid = new byte[3];
            invalid[2] = 0xe7;
            try { h = codec.GetCharCount(invalid); }
            catch (DecoderFallbackException ex)
            {
                h = Mix(h, ex.Index);
                h = Mix(h, ex.BytesUnknown[0]);
            }
        }
        return h;
    }
}
