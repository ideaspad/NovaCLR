using System;
using System.Text;

public static class Encoding25Cases
{
    private static string Replacement(int x) =>
        x == 0 ? "" : x == 1 ? "?" : x == -1 ? "\0" : x < 0 ? "A\U0001F600" : "XY";

    private static int Hash(string text)
    {
        int hash = 1;
        for (int i = 0; i < text.Length; i++) hash = unchecked(hash * 31 + text[i]);
        return hash;
    }

    public static int Encoder(int x)
    {
        var fallback = new EncoderReplacementFallback(Replacement(x));
        return Hash(fallback.DefaultString) * 7 + fallback.MaxCharCount;
    }

    public static int Decoder(int x)
    {
        var fallback = new DecoderReplacementFallback(Replacement(x));
        return Hash(fallback.DefaultString) * 5 + fallback.MaxCharCount;
    }

    public static int DefaultReplacement(int x)
    {
        var encoder = new EncoderReplacementFallback();
        var decoder = new DecoderReplacementFallback();
        return Hash(encoder.DefaultString) + Hash(decoder.DefaultString) * 17 +
               encoder.MaxCharCount + 3 * decoder.MaxCharCount;
    }

    public static int Exceptions(int x) =>
        new EncoderExceptionFallback().MaxCharCount * 5 + new DecoderExceptionFallback().MaxCharCount;

    public static int Shared(int x)
    {
        EncoderFallback encoder = x > 0 ? EncoderFallback.ExceptionFallback : EncoderFallback.ReplacementFallback;
        DecoderFallback decoder = x < 0 ? DecoderFallback.ExceptionFallback : DecoderFallback.ReplacementFallback;
        return encoder.MaxCharCount + decoder.MaxCharCount * 3 +
               (encoder == EncoderFallback.ReplacementFallback ? 11 : 0) +
               (decoder == DecoderFallback.ExceptionFallback ? 17 : 0);
    }

    public static int EncodingDefaults(int x)
    {
        Encoding e = x == 0 ? Encoding.ASCII : x == 1 ? Encoding.Latin1 :
            x == -1 ? Encoding.Unicode : new UTF8Encoding(false, x < 0);
        return e.EncoderFallback.MaxCharCount + 5 * e.DecoderFallback.MaxCharCount +
               (e.EncoderFallback == e.EncoderFallback ? 13 : 0) +
               (e.DecoderFallback == e.DecoderFallback ? 23 : 0);
    }

    public static int InvalidReplacement(int x)
    {
        string invalid = x == 0 ? null : x == 1 ? "\uD800" : x == -1 ? "\uDFFF" :
            x < 0 ? "a\uD800b" : "\uD800\uD800";
        int code = 0;
        try { code += new EncoderReplacementFallback(invalid).MaxCharCount; }
        catch (ArgumentNullException) { code += 3; }
        catch (ArgumentException) { code += 5; }
        try { code += new DecoderReplacementFallback(invalid).MaxCharCount; }
        catch (ArgumentNullException) { code += 13; }
        catch (ArgumentException) { code += 17; }
        return code;
    }

    public static int CodecIdentity(int x)
    {
        Encoding e = x == 0 ? Encoding.ASCII : x == 1 ? Encoding.Latin1 :
            x == -1 ? Encoding.UTF8 : new UTF8Encoding(false, x < 0);
        return (e.EncoderFallback == EncoderFallback.ReplacementFallback ? 1 : 0) +
               (e.DecoderFallback == DecoderFallback.ReplacementFallback ? 2 : 0) +
               (e.EncoderFallback == EncoderFallback.ExceptionFallback ? 4 : 0) +
               (e.DecoderFallback == DecoderFallback.ExceptionFallback ? 8 : 0) +
               (e.EncoderFallback == Encoding.UTF8.EncoderFallback ? 16 : 0) +
               (e.DecoderFallback == Encoding.UTF8.DecoderFallback ? 32 : 0);
    }
}
