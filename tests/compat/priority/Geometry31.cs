using System;
using System.Numerics;

public static class Geometry31Cases
{
    // Transcendental approximations can differ in the lowest bits across SIMD backends.
    private static int Scaled(float x) => (int)(x * 10000f);

    private static int Bits(Vector2 v) =>
        unchecked((BitConverter.SingleToInt32Bits(v[0]) * 31 + BitConverter.SingleToInt32Bits(v[1])));

    private static int Sample(Vector2 v) =>
        unchecked((Scaled(v[0]) * 31 + Scaled(v[1])));

    public static int Vector2Functions(int x)
    {
        float f = (x & 1) + 0.5f;
        var a = new Vector2(f, 0.25f);
        int h = Sample(Vector2.Log(a));
        h = unchecked(h * 31 + Sample(Vector2.Log2(a)));
        h = unchecked(h * 31 + Sample(Vector2.Exp(a)));
        h = unchecked(h * 31 + Sample(Vector2.Sin(a)));
        h = unchecked(h * 31 + Sample(Vector2.Cos(a)));
        h = unchecked(h * 31 + Bits(Vector2.Hypot(new Vector2(3f), new Vector2(4f))));
        return unchecked(h * 31 + Bits(Vector2.MultiplyAddEstimate(a, a, -a)));
    }

    public static int Vector2Rounding(int x)
    {
        var v = new Vector2(-0.5f, 2.5f);
        int h = Bits(Vector2.Round(v, MidpointRounding.ToEven));
        h = unchecked(h * 31 + Bits(Vector2.Round(v, MidpointRounding.AwayFromZero)));
        h = unchecked(h * 31 + Bits(Vector2.Round(v, MidpointRounding.ToZero)));
        h = unchecked(h * 31 + Bits(Vector2.Round(v, MidpointRounding.ToNegativeInfinity)));
        h = unchecked(h * 31 + Bits(Vector2.Round(v, MidpointRounding.ToPositiveInfinity)));
        h = unchecked(h * 31 + Bits(Vector2.Shuffle(v, (byte)x, 0)));
        try { return h ^ Bits(Vector2.Round(v, (MidpointRounding)(x | 8))); }
        catch (ArgumentException) { return h; }
    }

    private static int Bits(Vector3 v) =>
        unchecked(((BitConverter.SingleToInt32Bits(v[0]) * 31 + BitConverter.SingleToInt32Bits(v[1])) * 31 + BitConverter.SingleToInt32Bits(v[2])));

    private static int Sample(Vector3 v) =>
        unchecked(((Scaled(v[0]) * 31 + Scaled(v[1])) * 31 + Scaled(v[2])));

    public static int Vector3Functions(int x)
    {
        float f = (x & 1) + 0.5f;
        var a = new Vector3(f, 0.25f, 1.25f);
        int h = Sample(Vector3.Log(a));
        h = unchecked(h * 31 + Sample(Vector3.Log2(a)));
        h = unchecked(h * 31 + Sample(Vector3.Exp(a)));
        h = unchecked(h * 31 + Sample(Vector3.Sin(a)));
        h = unchecked(h * 31 + Sample(Vector3.Cos(a)));
        h = unchecked(h * 31 + Bits(Vector3.Hypot(new Vector3(3f), new Vector3(4f))));
        return unchecked(h * 31 + Bits(Vector3.MultiplyAddEstimate(a, a, -a)));
    }

    public static int Vector3Rounding(int x)
    {
        var v = new Vector3(-0.5f, 2.5f, -1.5f);
        int h = Bits(Vector3.Round(v, MidpointRounding.ToEven));
        h = unchecked(h * 31 + Bits(Vector3.Round(v, MidpointRounding.AwayFromZero)));
        h = unchecked(h * 31 + Bits(Vector3.Round(v, MidpointRounding.ToZero)));
        h = unchecked(h * 31 + Bits(Vector3.Round(v, MidpointRounding.ToNegativeInfinity)));
        h = unchecked(h * 31 + Bits(Vector3.Round(v, MidpointRounding.ToPositiveInfinity)));
        h = unchecked(h * 31 + Bits(Vector3.Shuffle(v, (byte)x, 0, 1)));
        try { return h ^ Bits(Vector3.Round(v, (MidpointRounding)(x | 8))); }
        catch (ArgumentException) { return h; }
    }

    private static int Bits(Vector4 v) =>
        unchecked((((BitConverter.SingleToInt32Bits(v[0]) * 31 + BitConverter.SingleToInt32Bits(v[1])) * 31 + BitConverter.SingleToInt32Bits(v[2])) * 31 + BitConverter.SingleToInt32Bits(v[3])));

    private static int Sample(Vector4 v) =>
        unchecked((((Scaled(v[0]) * 31 + Scaled(v[1])) * 31 + Scaled(v[2])) * 31 + Scaled(v[3])));

    public static int Vector4Functions(int x)
    {
        float f = (x & 1) + 0.5f;
        var a = new Vector4(f, 0.25f, 1.25f, 1.75f);
        int h = Sample(Vector4.Log(a));
        h = unchecked(h * 31 + Sample(Vector4.Log2(a)));
        h = unchecked(h * 31 + Sample(Vector4.Exp(a)));
        h = unchecked(h * 31 + Sample(Vector4.Sin(a)));
        h = unchecked(h * 31 + Sample(Vector4.Cos(a)));
        h = unchecked(h * 31 + Bits(Vector4.Hypot(new Vector4(3f), new Vector4(4f))));
        return unchecked(h * 31 + Bits(Vector4.MultiplyAddEstimate(a, a, -a)));
    }

    public static int Vector4Rounding(int x)
    {
        var v = new Vector4(-0.5f, 2.5f, -1.5f, 3.5f);
        int h = Bits(Vector4.Round(v, MidpointRounding.ToEven));
        h = unchecked(h * 31 + Bits(Vector4.Round(v, MidpointRounding.AwayFromZero)));
        h = unchecked(h * 31 + Bits(Vector4.Round(v, MidpointRounding.ToZero)));
        h = unchecked(h * 31 + Bits(Vector4.Round(v, MidpointRounding.ToNegativeInfinity)));
        h = unchecked(h * 31 + Bits(Vector4.Round(v, MidpointRounding.ToPositiveInfinity)));
        h = unchecked(h * 31 + Bits(Vector4.Shuffle(v, (byte)x, 0, 1, 255)));
        try { return h ^ Bits(Vector4.Round(v, (MidpointRounding)(x | 8))); }
        catch (ArgumentException) { return h; }
    }
}
