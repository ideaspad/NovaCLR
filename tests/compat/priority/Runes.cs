#nullable disable
using System;
using System.Text;

public static class RuneCases
{
    private static int Scalar(int x) =>
        x == 0 ? 0 : x == 1 ? 0x7f : x == -1 ? 0x7ff : x < 0 ? 0xffff : 0x10ffff;

    private static string Text(int x) =>
        x == 0 ? "0A! " : x == 1 ? "ßİıΣ" : x == -1 ? "\0$\u00bd\u2029" :
        x < 0 ? "\U00010400\U00010428\U0001d7db" : "\U0001f680\u2165中";

    public static int Construct(int x)
    {
        int v = Scalar(x);
        char c = (char)(x & 0x7fff);
        Rune a = new Rune(c);
        Rune b = new Rune(v);
        Rune d = new Rune((uint)v);
        Rune e = new Rune('\ud83d', '\ude80');
        if (a != (Rune)c || b != (Rune)v || d != (Rune)(uint)v) return -1;
        return a.Value ^ b.Value ^ d.GetHashCode() ^ e.Value;
    }

    public static int Sequences(int x)
    {
        var r = new Rune(Scalar(x));
        string s = r.ToString();
        if (Rune.GetRuneAt(s, 0) != r || s.Length != r.Utf16SequenceLength) return -1;
        return (r.IsAscii ? 1 : 0) | (r.IsBmp ? 2 : 0) | (r.Plane << 2)
            | (r.Utf8SequenceLength << 8) | (r.Utf16SequenceLength << 12);
    }

    public static int Ordering(int x)
    {
        var a = new Rune(Scalar(x));
        var b = new Rune(0x7ff);
        int flags = (a == b ? 1 : 0) | (a != b ? 2 : 0)
            | (a < b ? 4 : 0) | (a <= b ? 8 : 0)
            | (a > b ? 16 : 0) | (a >= b ? 32 : 0)
            | (a.Equals(b) ? 64 : 0);
        return a.CompareTo(b) * 128 + flags;
    }

    public static int Classification(int x)
    {
        string s = Text(x);
        int hash = 0;
        for (int i = 0; i < s.Length;)
        {
            Rune r = Rune.GetRuneAt(s, i);
            int bits = (Rune.IsControl(r) ? 1 : 0)
                | (Rune.IsDigit(r) ? 2 : 0)
                | (Rune.IsLetter(r) ? 4 : 0)
                | (Rune.IsLetterOrDigit(r) ? 8 : 0)
                | (Rune.IsLower(r) ? 16 : 0)
                | (Rune.IsNumber(r) ? 32 : 0)
                | (Rune.IsPunctuation(r) ? 64 : 0)
                | (Rune.IsSeparator(r) ? 128 : 0)
                | (Rune.IsSymbol(r) ? 256 : 0)
                | (Rune.IsUpper(r) ? 512 : 0)
                | (Rune.IsWhiteSpace(r) ? 1024 : 0)
                | ((int)Rune.GetUnicodeCategory(r) << 11);
            hash = unchecked(hash * 31 + bits);
            hash = unchecked(hash * 31 + (int)(2 * Rune.GetNumericValue(r)));
            i += r.Utf16SequenceLength;
        }
        return hash;
    }

    public static int InvariantCase(int x)
    {
        string s = Text(x);
        int hash = 0;
        for (int i = 0; i < s.Length;)
        {
            Rune r = Rune.GetRuneAt(s, i);
            hash = unchecked(hash * 31 + Rune.ToUpperInvariant(r).Value);
            hash = unchecked(hash * 31 + Rune.ToLowerInvariant(r).Value);
            i += r.Utf16SequenceLength;
        }
        return hash;
    }

    public static int TryIntegers(int x)
    {
        int v = x == 1 ? 0xd800 : x == 0 ? 0x10ffff : x;
        Rune a = Rune.ReplacementChar;
        Rune b = Rune.ReplacementChar;
        if (Rune.TryCreate(v, out a) != Rune.IsValid(v)) return -1;
        if (Rune.TryCreate((uint)v, out b) != Rune.IsValid((uint)v)) return -2;
        return a.Value + b.Value;
    }

    public static int TryCharacters(int x)
    {
        char c = x == 0 ? '\ud83d' : x == 1 ? '\ude80' : (char)x;
        Rune a = Rune.ReplacementChar;
        bool single = Rune.TryCreate(c, out a);
        Rune saved = a;
        bool pair = Rune.TryCreate(c, '\ude80', out a);
        return (single ? 1 : 0) + (pair ? 2 : 0) + 4 * saved.Value + 8 * a.Value;
    }

    public static int TryText(int x)
    {
        string s = x == 0 ? "\ud800" : x == 1 ? "\U0001f680" : x < 0 ? "\udc00" : "A";
        Rune r = Rune.ReplacementChar;
        Rune copy = r;
        bool success = Rune.TryGetRuneAt(s, 0, out r);
        return copy.Value + (success ? 2 * r.Value : -r.Value);
    }

    public static int BadText(int x)
    {
        Rune r = Rune.ReplacementChar;
        try { return Rune.TryGetRuneAt(x == 0 ? null : "a", x, out r) ? r.Value : 0; }
        catch (ArgumentNullException) { return 11 + r.Value; }
        catch (ArgumentOutOfRangeException) { return 12 + r.Value; }
    }

    public static int BadSurrogate(int x)
    {
        try { return Rune.GetRuneAt(x == 0 ? "\ud800" : "\U0001f680", x == 0 ? 0 : 1).Value; }
        catch (ArgumentException) { return 13; }
    }

    public static int BadConstructor(int x)
    {
        try
        {
            if (x == 0) return new Rune('\udfff').Value;
            if (x == 1) return new Rune('\ud800', 'a').Value;
            if (x == -1) return new Rune((uint)x).Value;
            return new Rune(x).Value;
        }
        catch (ArgumentOutOfRangeException) { return 14; }
    }

    public static int DecodeChars(int x)
    {
        string s = x == 0 ? "" : x == 1 ? "\ud800" : x == -1 ? "\udc00" :
            x < 0 ? "\U0001f680!" : "a\U00010400";
        int start = (int)Rune.DecodeFromUtf16(s, out Rune first, out int a);
        int end = (int)Rune.DecodeLastFromUtf16(s, out Rune last, out int b);
        return first.Value * 31 + last.Value * 7 + (start << 6) + (end << 4) + (a << 2) + b;
    }

    public static int DecodeBytes(int x)
    {
        byte[] bytes = new byte[6];
        bytes[1] = 0xf0;
        bytes[2] = (byte)(x < 0 ? 0x80 : 0x9f);
        bytes[3] = 0x9a;
        bytes[4] = 0x80;
        bytes[5] = 0x41;
        ReadOnlySpan<byte> source = bytes;
        source = source.Slice(1, x == 0 ? 0 : x == 1 ? 3 : x == -1 ? 2 : x < 0 ? 5 : 4);
        int start = (int)Rune.DecodeFromUtf8(source, out Rune first, out int a);
        int end = (int)Rune.DecodeLastFromUtf8(source, out Rune last, out int b);
        return first.Value * 31 + last.Value * 7 + (start << 8) + (end << 6) + (a << 3) + b;
    }

    public static int EncodeBytes(int x)
    {
        var scalar = new Rune(Scalar(x));
        byte[] bytes = new byte[6];
        bytes[0] = 17;
        bytes[5] = 19;
        Span<byte> full = bytes;
        Span<byte> middle = full.Slice(1, 4);
        int length = scalar.EncodeToUtf8(middle);
        if (!scalar.TryEncodeToUtf8(middle, out int count) || length != count) return -1;
        int hash = length;
        for (int i = 0; i < bytes.Length; ++i) hash = unchecked(hash * 31 + bytes[i]);
        return hash;
    }

    public static int ShortDestination(int x)
    {
        var scalar = new Rune(Scalar(x));
        byte[] bytes = new byte[4];
        bytes[0] = 17;
        Span<byte> full = bytes;
        Span<byte> shortView = full.Slice(0, scalar.Utf8SequenceLength - 1);
        if (scalar.TryEncodeToUtf8(shortView, out int count) || count != 0) return -1;
        try { return scalar.EncodeToUtf8(shortView); }
        catch (ArgumentException) { return bytes[0]; }
    }
}
