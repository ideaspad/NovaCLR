using System;
using System.Text;

public static class Text31Cases
{
    private static int Page(int x) =>
        x == 0 ? 20127 : x == 1 ? 28591 : x == -1 ? 65001 : x < 0 ? 1200 : 12001;

    public static int StrictPage(int x)
    {
        Encoding encoding = Encoding.GetEncoding(Page(x), EncoderFallback.ExceptionFallback,
            DecoderFallback.ExceptionFallback);
        int hash = encoding.CodePage + encoding.GetPreamble().Length * 3;
        if (encoding.IsReadOnly) hash += 5;
        if (encoding.EncoderFallback == EncoderFallback.ExceptionFallback) hash += 7;
        if (encoding.DecoderFallback == DecoderFallback.ExceptionFallback) hash += 11;
        try { hash += encoding.GetByteCount("A\uD800"); }
        catch (EncoderFallbackException) { hash += 13; }
        byte[] data = new byte[1];
        data[0] = 0xff;
        try { hash += encoding.GetString(data)[0]; }
        catch (DecoderFallbackException) { hash += 17; }
        return hash;
    }

    public static int SingleByteName(int x)
    {
        string name = x < 0 ? "iso-8859-1" : "us-ascii";
        EncoderFallback enc = x == 1 || x == -1
            ? EncoderFallback.ExceptionFallback : EncoderFallback.ReplacementFallback;
        DecoderFallback dec = x > 0 ? DecoderFallback.ExceptionFallback : DecoderFallback.ReplacementFallback;
        Encoding e = Encoding.GetEncoding(name, enc, dec);
        int hash = e.CodePage + (e.EncoderFallback == enc ? 3 : 0) + (e.DecoderFallback == dec ? 5 : 0);
        try { hash += e.GetBytes("A\u0100\u00E9")[1]; }
        catch (EncoderFallbackException) { hash += 13; }
        byte[] data = new byte[1];
        data[0] = 0xff;
        try { hash += e.GetString(data)[0]; }
        catch (DecoderFallbackException) { hash += 17; }
        return hash;
    }

    public static int NullPolicy(int x)
    {
        try
        {
            return Encoding.GetEncoding(Page(x), x >= 0 ? null : EncoderFallback.ExceptionFallback,
                x < 0 ? null : DecoderFallback.ExceptionFallback).CodePage;
        }
        catch (ArgumentNullException) { return 23; }
    }
}
