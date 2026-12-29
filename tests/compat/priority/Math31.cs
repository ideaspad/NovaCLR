using System;
using System.Runtime.InteropServices;

public static class Math31Cases
{
    private static int Digits(string text)
    {
        int result = text.Length;
        for (int i = 0; i < text.Length; ++i)
            result = unchecked(result * 37 + text[i]);
        return result;
    }

    public static int HalfRoundTrip(int x)
    {
        Half value = x == 0 ? Half.Epsilon : x == 1 ? (Half)65504 : x == -1 ? (Half)(-0.00001f) :
            x < 0 ? (Half)(-0.0f) : (Half)0.3333f;
        return Digits(value.ToString("g")) ^ (Digits(value.ToString("R")) * 5);
    }

    public static int General(int x)
    {
        float value = x == 0 ? -0.0f : x == 1 ? 0.00001f : x == -1 ? -0.0001f : (float)x;
        return Digits(value.ToString("G3")) + 7 * Digits(value.ToString("g7"));
    }

    public static int Exponents(int x)
    {
        double value = x == 0 ? double.Epsilon : x == 1 ? double.MaxValue :
            x == -1 ? -0.0 : x < 0 ? 9.99999 : 1.25;
        return Digits(value.ToString("E")) ^ Digits(value.ToString("e1"));
    }

    public static int Grouped(int x)
    {
        double value = x == 0 ? 999.999 : x == 1 ? 12345678.125 : x == -1 ? -0.0 : x;
        return Digits(value.ToString("N2")) ^ Digits(value.ToString("n0"));
    }

    public static int Native(int x)
    {
        NFloat value = new NFloat((double)x);
        return Digits(value.ToString("e3")) ^ Digits(value.ToString("N0"));
    }

    public static int Output(int x)
    {
        double value = x == 1 ? double.NaN : x == -1 ? double.NegativeInfinity : x;
        Span<byte> bytes = new byte[x == 0 ? 1 : 24];
        bool ok = value.TryFormat(bytes, out int written, "E2".AsSpan(), null);
        int score = ok ? written : -1;
        for (int i = 0; i < written; ++i)
            score = unchecked(score * 37 + bytes[i]);
        return score;
    }
}

