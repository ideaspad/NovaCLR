#nullable disable
using System;
using System.Text;

public static class Text21Cases
{
    private static string Input(int x)
    {
        if (x == 0) return "";
        if (x == 1) return "A\0z";
        if (x == -1) return "éΩ☃\U0001F680";
        if (x < 0) return "\uD800x\uDC00!";
        return "Ł‘”\uFF21Ÿ\uD800";
    }

    private static int Hash(string text)
    {
        int h = text.Length;
        for (int i = 0; i < text.Length; ++i) h = unchecked(h * 31 + text[i]);
        return h;
    }

    private static int Bytes(byte[] data)
    {
        int h = data.Length;
        for (int i = 0; i < data.Length; ++i) h = unchecked(h * 37 + data[i]);
        return h;
    }

    private static int RoundTrip(Encoding encoding, string input)
    {
        byte[] data = encoding.GetBytes(input);
        int h = Bytes(data);
        if (encoding.GetByteCount(input) != data.Length) return -1;
        string decoded = encoding.GetString(data);
        if (encoding.GetCharCount(data) != decoded.Length) return -2;
        char[] chars = encoding.GetChars(data);
        h = unchecked(h * 31 + Hash(decoded));
        return unchecked(h * 31 + Hash(new string(chars)));
    }

    public static int Utf8(int x) => RoundTrip(Encoding.UTF8, Input(x));
    public static int Utf16(int x) => RoundTrip(Encoding.Unicode, Input(x)) ^
        RoundTrip(Encoding.BigEndianUnicode, Input(x));
    public static int SingleByte(int x) => RoundTrip(Encoding.ASCII, Input(x)) * 17 +
        RoundTrip(Encoding.Latin1, Input(x));
    public static int Utf32(int x) => RoundTrip(Encoding.UTF32, Input(x)) * 31 +
        RoundTrip(Encoding.GetEncoding(12001), Input(x));

    private static int Meta(Encoding e, int n)
    {
        int h = e.CodePage + e.WindowsCodePage * 31;
        h = unchecked(h * 7 + Hash(e.WebName) + Hash(e.HeaderName) + Hash(e.BodyName) + Hash(e.EncodingName));
        if (e.IsBrowserDisplay) h ^= 1;
        if (e.IsBrowserSave) h ^= 2;
        if (e.IsMailNewsDisplay) h ^= 4;
        if (e.IsMailNewsSave) h ^= 8;
        if (e.IsReadOnly) h ^= 16;
        if (e.IsSingleByte) h ^= 32;
        if (e.IsAlwaysNormalized()) h ^= 64;
        if (e.IsAlwaysNormalized(NormalizationForm.FormD)) h ^= 128;
        h ^= Bytes(e.GetPreamble());
        h = unchecked(h * 13 + e.Preamble.Length);
        return unchecked(h * 7 + e.GetMaxByteCount(n) + 3 * e.GetMaxCharCount(n));
    }

    public static int Properties(int x)
    {
        int n = x & 15;
        int h = Meta(Encoding.Default, n) + Meta(Encoding.UTF8, n) * 3;
        h += Meta(Encoding.Unicode, n) + Meta(Encoding.BigEndianUnicode, n) * 7;
        h += Meta(Encoding.ASCII, n) + Meta(Encoding.Latin1, n) * 13;
        return h ^ Meta(Encoding.UTF32, n) ^ Meta(Encoding.GetEncoding("utf-32be"), n);
    }

    public static int Constructors(int x)
    {
        int n = x & 31;
        int h = Meta(new UTF8Encoding(), n);
        h += Meta(new UTF8Encoding(x < 0), n);
        h += Meta(new UTF8Encoding(x > 0, true), n);
        h += Meta(new UnicodeEncoding(), n);
        h += Meta(new UnicodeEncoding(true, false), n);
        h += Meta(new UnicodeEncoding(false, true, true), n);
        h += Meta(new ASCIIEncoding(), n);
        h += Meta(new UTF32Encoding(), n);
        h += Meta(new UTF32Encoding(true, false), n);
        return h + Meta(new UTF32Encoding(false, true, true), n);
    }

    public static int Arrays(int x)
    {
        Encoding e = Encoding.GetEncoding("UTF-8");
        string text = "~" + Input(x) + "!";
        char[] chars = text.ToCharArray();
        int n = text.Length - 2;
        int h = e.GetByteCount(chars) + e.GetByteCount(chars, 1, n) * 7 + e.GetByteCount(text, 1, n) * 11;
        h += Bytes(e.GetBytes(chars)) + Bytes(e.GetBytes(chars, 1, n)) * 19 + Bytes(e.GetBytes(text, 1, n));
        var data = new byte[64];
        int b = e.GetBytes(chars, 1, n, data, 3);
        h ^= Bytes(data);
        b += e.GetBytes(text, 1, n, data, 3);
        int count = b / 2;
        h ^= Hash(e.GetString(data, 3, count));
        h ^= e.GetCharCount(data, 3, count);
        h += Hash(new string(e.GetChars(data, 3, count)));
        var units = new char[32];
        h += e.GetChars(data, 3, count, units, 4);
        return h ^ Hash(new string(units));
    }

    public static int Spans(int x)
    {
        Encoding e = Encoding.UTF8;
        ReadOnlySpan<char> input = Input(x);
        var bytes = new byte[64];
        Span<byte> buffer = bytes;
        int n = e.GetBytes(input, buffer.Slice(2));
        ReadOnlySpan<byte> view = buffer.Slice(2, n);
        int h = e.GetCharCount(view) + e.GetByteCount(input) + Hash(e.GetString(view));
        var chars = new char[32];
        Span<char> output = chars;
        h += e.GetChars(view, output.Slice(1));
        return h ^ Bytes(bytes) ^ Hash(new string(chars));
    }

    private static int Small(Encoding e, int n)
    {
        var data = new byte[n];
        var chars = new char[n];
        int h = e.TryGetBytes("ABCDé", data, out int b) ? 1 : 0;
        if (e.TryGetChars(e.GetBytes("ABCDé"), chars, out int c)) h += 2;
        return h + 7 * b + 11 * c + Bytes(data) + Hash(new string(chars));
    }

    public static int BufferLimits(int x)
    {
        int n = x & 3;
        return Small(Encoding.UTF8, n) + Small(Encoding.Unicode, n) * 5 + Small(Encoding.ASCII, n) * 7;
    }

    public static int Transcode(int x)
    {
        Encoding a = Encoding.GetEncoding(65001);
        Encoding b = Encoding.GetEncoding("UTF-16BE");
        byte[] input = a.GetBytes(Input(x));
        byte[] middle = Encoding.Convert(a, b, input);
        return Bytes(middle) + 13 * Bytes(Encoding.Convert(b, a, middle, 0, middle.Length));
    }

    public static int Strict(int x)
    {
        Encoding strict = new UTF8Encoding(false, true);
        int h = x;
        var invalid = new byte[2];
        invalid[0] = 0xF0;
        invalid[1] = 0x80;
        try { h += strict.GetString(invalid).Length; } catch (DecoderFallbackException) { h ^= 1; }
        try { h += strict.GetByteCount("\uD800"); } catch (EncoderFallbackException) { h ^= 2; }
        strict = new UnicodeEncoding(true, false, true);
        try { h += strict.GetCharCount(invalid, 0, 1); } catch (DecoderFallbackException) { h ^= 4; }
        try { h += strict.GetBytes("\uDC00").Length; } catch (EncoderFallbackException) { h ^= 8; }
        return h + Hash(Encoding.UTF8.GetString(invalid));
    }

    public static int Errors(int x)
    {
        Encoding e = Encoding.UTF8;
        int h = x;
        try { h += e.GetBytes((string)null).Length; } catch (ArgumentNullException) { h ^= 1; }
        try { h += e.GetByteCount("A", 1, 1); } catch (ArgumentOutOfRangeException) { h ^= 2; }
        try { h += e.GetMaxByteCount(int.MaxValue); } catch (ArgumentOutOfRangeException) { h ^= 4; }
        try { h += Encoding.GetEncoding("utf8").CodePage; } catch (ArgumentException) { h ^= 8; }
        try { h += Encoding.GetEncoding(1252).CodePage; } catch (NotSupportedException) { h ^= 16; }
        var data = new byte[2];
        try { h += e.GetBytes("abc", 0, 3, data, 0); } catch (ArgumentException) { h ^= 32; }
        return h + Bytes(data);
    }
}
