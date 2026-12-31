namespace Independent;

public static class Numbers
{
    // Arguments select values, not answers. Include both zero signs, NaN,
    // subnormals, non-integral negatives and both finite overflow directions.
    private static float Single(int x) =>
        x == 0 ? 0f : x == -1 ? -0f : x == 1 ? float.NaN :
        x == 2 ? float.PositiveInfinity : x == -2 ? float.NegativeInfinity :
        x == 3 ? float.Epsilon : x == -3 ? -float.Epsilon :
        x == 4 ? float.MaxValue : x == -4 ? float.MinValue :
        x == 6 ? 128.75f : x == -6 ? -128.75f :
        x == 8 ? 1f : x == -8 ? -1f : x - 0.75f;

    private static double Double(int x) =>
        x == 0 ? 0d : x == -1 ? -0d : x == 1 ? double.NaN :
        x == 2 ? double.PositiveInfinity : x == -2 ? double.NegativeInfinity :
        x == 3 ? double.Epsilon : x == -3 ? -double.Epsilon :
        x == 4 ? double.MaxValue : x == -4 ? double.MinValue :
        x == 5 ? 4294967295.5 : x == -5 ? -4294967295.5 :
        x == 6 ? 128.75 : x == -6 ? -128.75 :
        x == 7 ? 1e100 : x == -7 ? -1e100 :
        x == 8 ? 1d : x == -8 ? -1d : x - 0.75;

    private static float Mix(float x, float y) => -(x + y) * 13.25f / (y - 1.25f) % 19.5f;
    private static double Mix(double x, double y) => -(x + y) * 13.25 / (y - 1.25) % 19.5;

    public static int FloatMath(int x) => (int)(Mix(Single(x), 4.75f) * 1000f);
    public static int DoubleMath(int x) => (int)(Mix(Double(x), 4.75) * 1000d);
    public static int ReciprocalF(int x) => 1f / Single(x) < 0f ? -1 : 1;
    public static int ReciprocalD(int x) => 1d / Double(x) < 0d ? -1 : 1;
    public static int Narrow(int x) => (int)((float)Double(x) - Double(x));
    public static int Widen(int x) => (int)((double)Single(x) - x);

    private static int Order(float x, float y)
    {
        int value = 0;
        if (x < y) value += 1;
        if (x <= y) value += 2;
        if (x == y) value += 4;
        if (x != y) value += 8;
        if (x >= y) value += 16;
        if (x > y) value += 32;
        return value;
    }

    private static int Order(double x, double y)
    {
        int value = 0;
        if (x < y) value += 1;
        if (x <= y) value += 2;
        if (x == y) value += 4;
        if (x != y) value += 8;
        if (x >= y) value += 16;
        if (x > y) value += 32;
        return value;
    }

    public static int OrderF(int x) => 100 * Order(Single(x), 0f) + Order(0f, Single(x));
    public static int OrderD(int x) => 100 * Order(Double(x), 0d) + Order(0d, Double(x));

    public static int I32F(int x) => unchecked((int)Single(x));
    public static int U32F(int x) => unchecked((int)(uint)Single(x));
    public static int I32D(int x) => unchecked((int)Double(x));
    public static int U32D(int x) => unchecked((int)(uint)Double(x));
    public static int I8F(int x) => unchecked((sbyte)Single(x));
    public static int U8F(int x) => unchecked((byte)Single(x));
    public static int I8D(int x) => unchecked((sbyte)Double(x));
    public static int U8D(int x) => unchecked((byte)Double(x));
    public static int I16F(int x) => unchecked((short)Single(x));
    public static int U16F(int x) => unchecked((ushort)Single(x));
    public static int I16D(int x) => unchecked((short)Double(x));
    public static int U16D(int x) => unchecked((ushort)Double(x));

    // Retain both low bits and a scaled observation of the upper range.
    private static int Fold(long v) => unchecked((int)v ^ (int)((double)v / 8589934592.0));
    private static int Fold(ulong v) => unchecked((int)v ^ (int)((double)v / 17179869184.0));
    public static int I64F(int x) => Fold(unchecked((long)Single(x)));
    public static int U64F(int x) => Fold(unchecked((ulong)Single(x)));
    public static int I64D(int x) => Fold(unchecked((long)Double(x)));
    public static int U64D(int x) => Fold(unchecked((ulong)Double(x)));
    public static int NativeF(int x) => Fold(unchecked((nint)Single(x)));
    public static int UNativeF(int x) => Fold(unchecked((nuint)Single(x)));
    public static int NativeD(int x) => Fold(unchecked((nint)Double(x)));
    public static int UNativeD(int x) => Fold(unchecked((nuint)Double(x)));

    public static int UnsignedF(int x) => (int)((float)unchecked((uint)x) / 4f);
    public static int UnsignedD(int x) => (int)((double)unchecked((uint)x) / 4d);
    public static int WideF(int x) => (int)((float)((long)x * 4294967296L) / 8589934592f);
    public static int WideUnsignedF(int x) =>
        (int)((float)unchecked((ulong)(long)x) / 17179869184f);

    private struct Pair
    {
        public double First;
        public float Second;
    }

    public static int Stored(int x)
    {
        var pair = new Pair { First = Double(x), Second = Single(x) };
        var copy = pair;
        pair.Second = 47;
        return (int)(copy.First + copy.Second) + (int)pair.Second;
    }

    private static object Box(float x) => x;
    private static object Box(double x) => x;
    public static int BoxF(int x) => (int)(1f / (float)Box(Single(x)));
    public static int BoxD(int x) => (int)(1d / (double)Box(Double(x)));

    private static void Increase(ref float value, float delta) => value += delta;
    private static void Increase(ref double value, double delta) => value += delta;

    public static int ArrayF(int x)
    {
        var pair = new float[2];
        pair[0] = Single(x);
        pair[1] = 3.5f;
        Increase(ref pair[0], pair[1]);
        return unchecked((int)(pair[0] * 4f));
    }

    public static int ArrayD(int x)
    {
        var pair = new double[2];
        pair[0] = Double(x);
        pair[1] = -2.25;
        Increase(ref pair[0], pair[1]);
        return unchecked((int)(pair[0] * 4d));
    }
}
