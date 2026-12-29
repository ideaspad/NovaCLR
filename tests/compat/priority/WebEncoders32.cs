using System;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.Encodings.Web;
using System.Text.Unicode;

public static class WebEncoders32Cases
{
    private static int Mix(int h, int number) => unchecked(31 * h + number);

    private static int Hash(string text, int h)
    {
        for (int i = 0; i < text.Length; i++) h = Mix(h, text[i]);
        return Mix(h, text.Length);
    }

    private static int Inspect(TextEncoder encoder, int x)
    {
        string text = x < 0 ? "\"&+/'<>\\\u0060\b\t\n\f\r\0!" : "aé\u00a0α中\ufeff\ufffd🌐\ud800";
        int h = Hash(encoder.Encode(text), encoder.MaxOutputCharactersPerInputCharacter);
        h = Mix(h, encoder.WillEncode(x == 0 ? '<' : 'α') ? 3 : 5);
        return Mix(h, encoder.WillEncode(0x1f310) ? 7 : 11);
    }

    public static int WebDefaults(int x)
    {
        int h = Inspect(HtmlEncoder.Default, x);
        h = Mix(h, Inspect(UrlEncoder.Default, x));
        h = Mix(h, Inspect(JavaScriptEncoder.Default, x));
        return Mix(h, Inspect(JavaScriptEncoder.UnsafeRelaxedJsonEscaping, x));
    }

    public static int WebRanges(int x)
    {
        UnicodeRange[] ranges = new UnicodeRange[2];
        ranges[0] = UnicodeRanges.BasicLatin;
        ranges[1] = x == 0 ? UnicodeRanges.All : new UnicodeRange(160, 900);
        int h = Inspect(HtmlEncoder.Create(ranges), x);
        h = Mix(h, Inspect(UrlEncoder.Create(ranges), x));
        h = Mix(h, Inspect(JavaScriptEncoder.Create(ranges), x));
        return Mix(h, ranges[1].Length + ranges.Length);
    }

    public static int WebSnapshots(int x)
    {
        var original = new TextEncoderSettings(UnicodeRanges.All);
        original.ForbidCharacters("aé".ToCharArray());
        original.ForbidCharacter(x < 0 ? '!' : 'α');
        original.ForbidRange(new UnicodeRange(0x4e00, 256));
        var copy = new TextEncoderSettings(original);
        var html = HtmlEncoder.Create(original);
        original.Clear();
        int h = Inspect(html, x);
        h = Mix(h, Inspect(JavaScriptEncoder.Create(original), x));
        copy.AllowCharacters("αé".ToCharArray());
        copy.AllowCharacter('a');
        h = Mix(h, Inspect(UrlEncoder.Create(copy), x));
        copy.ForbidRanges(UnicodeRanges.BasicLatin, UnicodeRanges.Latin1Supplement);
        return Mix(h, Inspect(JavaScriptEncoder.Create(copy), x));
    }

    public static int WebCodePoints(int x)
    {
        var settings = new TextEncoderSettings();
        var points = settings.GetAllowedCodePoints();
        settings.AllowRange(new UnicodeRange(65, 2));
        settings.AllowRanges(new UnicodeRange(64, 3), new UnicodeRange(90, 1));
        int[] extra = new int[5];
        extra[0] = x;
        extra[1] = 0x10000;
        extra[2] = -1;
        extra[3] = 65;
        extra[4] = 0xd835;
        settings.AllowCodePoints(extra);
        int[] actual = points.ToArray();
        int h = actual.Length;
        for (int i = 0; i < actual.Length; ++i) h = Mix(h, actual[i]);
        return Hash(HtmlEncoder.Create(settings).Encode("ABCa"), h);
    }

    public static int WebWriter(int x)
    {
        var writer = new StringWriter();
        string value = x < 0 ? "<🌐>\0" : "é&<α>";
        HtmlEncoder.Default.Encode(writer, value);
        JavaScriptEncoder.Default.Encode(writer, value, 1, 2);
        UrlEncoder.Default.Encode(writer, value.ToCharArray(), 2, 2);
        return Hash(writer.ToString(), x);
    }

    public static int WebUtf16(int x)
    {
        string source = x == 0 ? "A\ud800" : "A🌐\ud800B";
        char[] buffer = new char[32];
        int h = x;
        for (int cap = 0; cap <= 24; ++cap)
        {
            buffer[cap + 1] = '!';
            var code = JavaScriptEncoder.UnsafeRelaxedJsonEscaping.Encode(source.AsSpan(),
                buffer.AsSpan(1, cap), out int read, out int written, x < 0);
            h = Mix(h, 10000 * (int)code + 100 * read + written);
            for (int i = 0; i < written; ++i) h = Mix(h, buffer[i + 1]);
            h = Mix(h, buffer[cap + 1]);
        }
        return h;
    }

    public static int WebUtf8(int x)
    {
        byte[] source = Encoding.UTF8.GetBytes("Aé🌐zz");
        source[7] = 0xe1;
        source[8] = 0x80;
        byte[] buffer = new byte[48];
        var encoder = UrlEncoder.Create(UnicodeRanges.All);
        int h = encoder.FindFirstCharacterToEncodeUtf8(source);
        h = Mix(h, encoder.FindFirstCharacterToEncodeUtf8(source.AsSpan(1, 2)));
        h = Mix(h, encoder.FindFirstCharacterToEncodeUtf8(source.AsSpan(7, 2)));
        for (int cap = 0; cap <= 26; ++cap)
        {
            buffer[cap + 1] = 91;
            var code = encoder.EncodeUtf8(source, buffer.AsSpan(1, cap), out int read, out int written, x < 0);
            h = Mix(h, 10000 * (int)code + 100 * read + written);
            for (int i = 0; i < written; ++i) h = Mix(h, buffer[i + 1]);
            h = Mix(h, buffer[cap + 1]);
        }
        return h;
    }

    public static int WebInvalidScalar(int x)
    {
        try { return HtmlEncoder.Default.WillEncode(x == 0 ? 0xd800 : x) ? 1 : 2; }
        catch (ArgumentOutOfRangeException e) { return Hash(e.ParamName!, x); }
    }

    public static int WebInvalidRange(int x)
    {
        try
        {
            var writer = new StringWriter();
            UrlEncoder.Default.Encode(writer, "abc", x, 4);
            return 0;
        }
        catch (ArgumentOutOfRangeException e) { return Hash(e.ParamName!, x); }
    }

    public static int WebNulls(int x)
    {
        try
        {
            if (x < 0) return HtmlEncoder.Create((TextEncoderSettings)null!).Encode("a").Length;
            if (x > 0) return HtmlEncoder.Create(new UnicodeRange[1]).Encode("b").Length;
            return JavaScriptEncoder.Default.Encode(null!).Length;
        }
        catch (ArgumentNullException e) { return Hash(e.ParamName!, x); }
    }

    public static int WebEmptyRanges(int x)
    {
        var settings = new TextEncoderSettings();
        settings.AllowRanges();
        settings.ForbidRanges();
        int h = Inspect(HtmlEncoder.Create(), x);
        h = Mix(h, Inspect(UrlEncoder.Create(), x));
        h = Mix(h, Inspect(JavaScriptEncoder.Create(), x));
        return Mix(h, Inspect(HtmlEncoder.Create(settings), x));
    }

    public static int WebBadRangeArray(int x)
    {
        var ranges = new UnicodeRange[1];
        ranges[0] = UnicodeRanges.BasicLatin;
        try
        {
            if (x == 0) ranges[0] = null!;
            int i = x < 0 ? x : x == 0 ? 0 : 1;
            return HtmlEncoder.Create(ranges[i]).Encode("a").Length;
        }
        catch (IndexOutOfRangeException) { return 17; }
        catch (ArgumentNullException e) { return Hash(e.ParamName!, x); }
    }

    public static int WebMalformedUtf8(int x)
    {
        byte[] source = new byte[9];
        source[0] = 65;
        source[1] = 0xe1;
        source[2] = 0x80;
        source[3] = 60;
        source[4] = 0xed;
        source[5] = x < 0 ? (byte)0xa0 : (byte)0x9f;
        source[6] = 0x80;
        source[7] = 0xf0;
        source[8] = 0x9f;
        var codec = JavaScriptEncoder.UnsafeRelaxedJsonEscaping;
        var buffer = new byte[48];
        var status = codec.EncodeUtf8(source, buffer, out int read, out int written, x != 0);
        int h = 10000 * (int)status + 100 * read + written;
        for (int i = 0; i < written; ++i) h = Mix(h, buffer[i]);
        return Mix(h, codec.FindFirstCharacterToEncodeUtf8(source));
    }

    public static int WebDelayedPoints(int x)
    {
        var source = new TextEncoderSettings(new UnicodeRange(0, 100));
        var copy = new TextEncoderSettings();
        var query = source.GetAllowedCodePoints().Skip(60).Take(12);
        if (x < 0) source.ForbidRange(new UnicodeRange(40, 12));
        copy.AllowCodePoints(query);
        source.Clear();
        copy.AllowCodePoints(query);
        return Hash(HtmlEncoder.Create(copy).Encode("!#@ABCLZ"), x);
    }

    public static int WebNullWriter(int x)
    {
        var html = HtmlEncoder.Default;
        try
        {
            if (x < 0) html.Encode(new StringWriter(), null!);
            if (x == 0) html.Encode(null!, "a");
            if (x > 0) html.Encode(new StringWriter(), (char[])null!, 0, 1);
            return 0;
        }
        catch (ArgumentNullException e) { return Hash(e.ParamName!, x); }
        catch (NullReferenceException) { return 91; }
    }
}
