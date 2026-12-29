using System;
using System.Text;

public static class Text32Cases
{
    private static Encoding Codec(int x) => x < 0 ? Encoding.Unicode :
        x > 1 ? Encoding.BigEndianUnicode : Encoding.UTF8;

    private static int Mix(int h, int item) => unchecked(h * 31 + item);

    private static string Replacement(int x) => x == 0 ? "" : x == 1 ? "?" :
        x == -1 ? "ab" : x < 0 ? "\U0001F605" : "A\0Z";

    public static int EncoderCursor(int x)
    {
        EncoderFallbackBuffer cursor = new EncoderReplacementFallbackBuffer(
            new EncoderReplacementFallback(Replacement(x)));
        int h = cursor.Fallback('\ud800', '\udff0', x) ? 3 : 7;
        h = Mix(h, cursor.Remaining);
        h = Mix(h, cursor.GetNextChar());
        if (cursor.MovePrevious()) h = Mix(h, 11);
        while (cursor.Remaining > 0) h = Mix(h, cursor.GetNextChar());
        h = Mix(h, cursor.GetNextChar());
        cursor.Reset();
        return Mix(h, cursor.Remaining);
    }

    public static int DecoderCursor(int x)
    {
        DecoderFallbackBuffer cursor = new DecoderReplacementFallbackBuffer(
            new DecoderReplacementFallback(Replacement(x)));
        byte[] unknown = new byte[2];
        unknown[0] = 240;
        unknown[1] = 153;
        int h = cursor.Fallback(unknown, x) ? 5 : 11;
        h = Mix(h, cursor.Remaining);
        h = Mix(h, cursor.GetNextChar());
        if (cursor.MovePrevious()) h = Mix(h, 19);
        while (cursor.Remaining > 0) h = Mix(h, cursor.GetNextChar());
        cursor.Reset();
        return Mix(h, cursor.Remaining);
    }

    public static int Reentry(int x)
    {
        EncoderFallback e = new EncoderReplacementFallback(Replacement(x));
        DecoderFallback d = new DecoderReplacementFallback(Replacement(x));
        EncoderFallbackBuffer a = e.CreateFallbackBuffer();
        DecoderFallbackBuffer b = d.CreateFallbackBuffer();
        byte[] unknown = new byte[1];
        int h = a.Fallback('!', x) ? 1 : 3;
        h += b.Fallback(unknown, x) ? 5 : 7;
        try { a.Fallback('?', x); }
        catch (ArgumentException) { h += 11; }
        try { b.Fallback(unknown, x); }
        catch (ArgumentException) { h += 13; }
        try { a.Fallback('x', '\udc00', x); }
        catch (ArgumentOutOfRangeException) { h += 17; }
        return Mix(h, a.Remaining + b.Remaining);
    }

    public static int EncoderFailure(int x)
    {
        EncoderFallbackBuffer buffer = new EncoderExceptionFallbackBuffer();
        try
        {
            if (x < 0) buffer.Fallback('\ud83d', '\ude80', x);
            else buffer.Fallback('X', x);
            return 3;
        }
        catch (EncoderFallbackException ex)
        {
            int h = Mix(ex.Index, ex.CharUnknown);
            h = Mix(h, ex.CharUnknownHigh);
            h = Mix(h, ex.CharUnknownLow);
            return Mix(h, ex.IsUnknownSurrogate() ? 5 : 7);
        }
    }

    public static int DecoderFailure(int x)
    {
        DecoderFallbackBuffer buffer = new DecoderExceptionFallbackBuffer();
        byte[] unknown = new byte[1];
        unknown[0] = (byte)x;
        try { buffer.Fallback(unknown, x); return 0; }
        catch (DecoderFallbackException ex)
        {
            return Mix(ex.Index, ex.BytesUnknown[0]) + (unknown == ex.BytesUnknown ? 7 : 11);
        }
    }

    public static int Policy(int x)
    {
        Encoding codec = Codec(x);
        Encoder encoder = codec.GetEncoder();
        Decoder decoder = codec.GetDecoder();
        int h = encoder.Fallback == codec.EncoderFallback ? 1 : 3;
        h = Mix(h, decoder.Fallback == codec.DecoderFallback ? 5 : 7);
        EncoderFallbackBuffer a = encoder.FallbackBuffer;
        DecoderFallbackBuffer b = decoder.FallbackBuffer;
        h = Mix(h, a == encoder.FallbackBuffer ? 11 : 13);
        h = Mix(h, b == decoder.FallbackBuffer ? 17 : 19);
        encoder.Fallback = EncoderFallback.ExceptionFallback;
        decoder.Fallback = DecoderFallback.ExceptionFallback;
        h = Mix(h, a == encoder.FallbackBuffer ? 23 : 29);
        h = Mix(h, b == decoder.FallbackBuffer ? 31 : 37);
        return Mix(h, encoder.Fallback.MaxCharCount + decoder.Fallback.MaxCharCount);
    }

    public static int EncodeParts(int x)
    {
        Encoder encoder = Codec(x).GetEncoder();
        char[] input = "A\U0001F605ß".ToCharArray();
        byte[] output = new byte[18];
        int h = encoder.GetByteCount(input, 0, 2, false);
        int n = encoder.GetBytes(input, 0, 2, output, 1, false);
        h = Mix(h, n);
        h = Mix(h, encoder.GetByteCount(input.AsSpan(2), true));
        int m = encoder.GetBytes(input.AsSpan(2), output.AsSpan(n + 1), true);
        h = Mix(h, m);
        for (int i = 1; i <= n + m; ++i) h = Mix(h, output[i]);
        encoder.Reset();
        return Mix(h, encoder.GetByteCount(input, 2, 1, true));
    }

    public static int DecodeParts(int x)
    {
        Encoding codec = Codec(x);
        Decoder decoder = codec.GetDecoder();
        byte[] input = codec.GetBytes("A\U0001F605ß");
        char[] output = new char[10];
        int h = decoder.GetCharCount(input, 0, 3);
        h = Mix(h, decoder.GetCharCount(input, 0, 3, true));
        int n = decoder.GetChars(input, 0, 3, output, 1);
        h = Mix(h, decoder.GetCharCount(input.AsSpan(3), true));
        int m = decoder.GetChars(input.AsSpan(3), output.AsSpan(n + 1), true);
        h = Mix(h, n + m);
        for (int i = 1; i <= n + m; ++i) h = Mix(h, output[i]);
        decoder.Reset();
        return Mix(h, decoder.GetChars(input, 0, 3, output, 0, true));
    }

    public static int ConvertArrays(int x)
    {
        Encoding codec = Codec(x);
        Encoder encoder = codec.GetEncoder();
        Decoder decoder = codec.GetDecoder();
        char[] input = "A\U0001F605ß".ToCharArray();
        byte[] bytes = new byte[20];
        encoder.Convert(input, 0, input.Length, bytes, 1, 3, true, out int read, out int used, out bool done);
        int h = Mix(read, used) + (done ? 5 : 11);
        encoder.Convert(input.AsSpan(read), bytes.AsSpan(used + 1), true, out int tail, out int more, out bool final);
        h = Mix(h, Mix(tail, more)) + (final ? 13 : 17);
        char[] chars = new char[10];
        decoder.Convert(bytes, 1, used + more, chars, 2, 2, true, out int taken, out int count, out bool complete);
        h = Mix(h, Mix(taken, count)) + (complete ? 19 : 23);
        decoder.Convert(bytes.AsSpan(1 + taken, used + more - taken), chars.AsSpan(2 + count), true,
            out int end, out int written, out bool ok);
        h = Mix(h, Mix(end, written)) + (ok ? 29 : 31);
        for (int i = 2; i < 2 + count + written; ++i) h = Mix(h, chars[i]);
        return h;
    }

    public static int StrictSplit(int x)
    {
        Decoder decoder = new UTF8Encoding(false, true).GetDecoder();
        byte[] data = new byte[3];
        data[0] = 0xe2;
        data[1] = 0x82;
        data[2] = (byte)(x & 127);
        char[] dest = new char[6];
        int h = decoder.GetChars(data, 0, 2, dest, 0, false);
        try { h += decoder.GetChars(data, 2, 1, dest, 0, true); }
        catch (DecoderFallbackException ex)
        {
            h = Mix(h, ex.Index);
            h = Mix(h, ex.BytesUnknown.Length);
            h = Mix(h, ex.BytesUnknown[0]);
        }
        decoder.Reset();
        return Mix(h, decoder.GetChars(data, 2, 1, dest, 0, true));
    }

    public static int ResetAndAlias(int x)
    {
        Encoding encoding = Codec(x);
        Encoder a = encoding.GetEncoder();
        Encoder b = a;
        Decoder decoder = encoding.GetDecoder();
        int h = a == encoding.GetEncoder() ? 0 : 11;
        a.Fallback = new EncoderReplacementFallback("ab");
        decoder.Fallback = new DecoderReplacementFallback("cd");
        EncoderFallbackBuffer ec = b.FallbackBuffer;
        DecoderFallbackBuffer dc = decoder.FallbackBuffer;
        byte[] unknown = new byte[1];
        ec.Fallback('X', x);
        dc.Fallback(unknown, x);
        try { a.Fallback = EncoderFallback.ExceptionFallback; }
        catch (ArgumentException) { h += 13; }
        try { decoder.Fallback = DecoderFallback.ExceptionFallback; }
        catch (ArgumentException) { h += 17; }
        b.Reset();
        decoder.Reset();
        h = Mix(h, ec.Remaining + dc.Remaining);
        h = Mix(h, a.FallbackBuffer == ec ? 19 : 23);
        h = Mix(h, decoder.FallbackBuffer == dc ? 29 : 31);
        return Mix(h, a.Fallback.MaxCharCount + decoder.Fallback.MaxCharCount);
    }

    public static int ShortOutput(int x)
    {
        Encoder encoder = Codec(x).GetEncoder();
        Decoder decoder = Codec(x).GetDecoder();
        byte[] bytes = Codec(x).GetBytes("\U0001f680");
        char[] chars = "\U0001f680".ToCharArray();
        int h = 3;
        try { encoder.Convert(chars, 0, 2, bytes, 0, 1, true, out int r, out int w, out bool complete); h += r + w; }
        catch (ArgumentException) { h += 5; }
        try { decoder.Convert(bytes.AsSpan(), chars.AsSpan(0, 1), true, out int r, out int w, out bool complete); h += r + w; }
        catch (ArgumentException) { h += 7; }
        encoder.Reset();
        decoder.Reset();
        return Mix(h, encoder.GetBytes(chars, 0, 2, bytes, 0, true) + decoder.GetChars(bytes, 0, bytes.Length, chars, 0));
    }

    public static int StrictUnit(int x)
    {
        Encoder encoder = Codec(x).GetEncoder();
        encoder.Fallback = EncoderFallback.ExceptionFallback;
        char[] input = "XY\ud800!".ToCharArray();
        int h = 3;
        try { h += encoder.GetByteCount(input, 1, 3, true); }
        catch (EncoderFallbackException ex)
        {
            h = Mix(h, ex.Index);
            h = Mix(h, ex.CharUnknown);
        }
        encoder.Reset();
        return Mix(h, encoder.GetByteCount(input.AsSpan(0, 2), true));
    }

    public static int NullCursor(int x)
    {
        int h = 11;
        try { h += new EncoderReplacementFallbackBuffer(null).Remaining; }
        catch (NullReferenceException) { h += 13; }
        try { h += new DecoderReplacementFallbackBuffer(null).Remaining; }
        catch (NullReferenceException) { h += 17; }
        Encoder encoder = Codec(x).GetEncoder();
        Decoder decoder = Codec(x).GetDecoder();
        try { encoder.Fallback = null; }
        catch (ArgumentNullException) { h += 19; }
        try { decoder.Fallback = null; }
        catch (ArgumentNullException) { h += 23; }
        return h;
    }

    public static int SingleByteStream(int x)
    {
        Encoding codec = x < 0 ? Encoding.Latin1 : Encoding.ASCII;
        Encoder encoder = codec.GetEncoder();
        Decoder decoder = codec.GetDecoder();
        if (x == int.MinValue || x == int.MaxValue)
            encoder.Fallback = new EncoderReplacementFallback("!");
        byte[] bytes = new byte[10];
        char[] output = new char[10];
        int h = encoder.GetByteCount("A\u0100\ud800".AsSpan(), false);
        int n = encoder.GetBytes("A\u0100\ud800".AsSpan(), bytes.AsSpan(), false);
        h = Mix(h, n);
        int m = encoder.GetBytes("\udc00é".AsSpan(), bytes.AsSpan(n), true);
        h = Mix(h, m);
        for (int i = 0; i < n + m; ++i) h = Mix(h, bytes[i]);
        bytes[1] = 0xff;
        int written = decoder.GetChars(bytes, 0, n + m, output, 0);
        for (int i = 0; i < written; ++i) h = Mix(h, output[i]);
        return h;
    }

    public static int SingleBytePartial(int x)
    {
        Encoder encoder = (x < 0 ? Encoding.Latin1 : Encoding.ASCII).GetEncoder();
        int capacity = x == 0 ? 1 : x == 1 || x == -1 ? 2 : 3;
        byte[] output = new byte[8];
        encoder.Convert("A\U0001F605".AsSpan(), output.AsSpan(0, capacity), true,
            out int read, out int used, out bool done);
        int h = Mix(read, used) + (done ? 7 : 13);
        h = Mix(h, encoder.FallbackBuffer.Remaining);
        encoder.Convert("B".AsSpan(), output.AsSpan(used), true, out int tail, out int written, out bool final);
        h = Mix(h, Mix(tail, written)) + (final ? 17 : 19);
        for (int i = 0; i < used + written; ++i) h = Mix(h, output[i]);
        return h;
    }

    public static int SingleByteStrict(int x)
    {
        Encoder encoder = (x < 0 ? Encoding.Latin1 : Encoding.ASCII).GetEncoder();
        encoder.Fallback = EncoderFallback.ExceptionFallback;
        byte[] bytes = new byte[5];
        int h = encoder.GetBytes("A\ud83d".AsSpan(), bytes.AsSpan(), false);
        try { h += encoder.GetBytes("\ude05".AsSpan(), bytes.AsSpan(), true); }
        catch (EncoderFallbackException ex)
        {
            h = Mix(h, ex.Index);
            h = Mix(h, ex.CharUnknownHigh);
            h = Mix(h, ex.CharUnknownLow);
        }
        encoder.Reset();
        return h;
    }
}
