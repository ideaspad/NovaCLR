#pragma warning disable CS1718
using System.Runtime.CompilerServices;

public static class Common
{
    public static float SingleFlow(float a, float b, bool negate)
    {
        float acc = Tail.SingleCore(a, b);
        if (negate)
            acc = -acc;
        return acc;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static long DoubleFlow(double a, float scale, bool flip)
    {
        double v = Tail.DoubleCore(a, (double)scale);
        if (flip)
            v = -v;
        if (v != v && scale < 0.0f)
            return -777L;
        return checked((long)v);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static uint Compare(double a, float b, double bias)
    {
        int mask = Tail.Unordered(a + bias, (double)b);
        double finite = (a == a && a > -1000.0 && a < 1000.0) ? a : 0.25;
        int trunc4 = (int)finite;
        long trunc8 = (long)(finite * 2.0);
        double value = (b == -1.0f)
            ? (a - 1.5)
            : (double)(mask + (trunc4 & 0xff) + ((int)trunc8 & 0xff));
        return checked((uint)value);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static ushort NativeNarrow(double a, float scale)
    {
        nuint packed = Tail.PackNative(a * (double)scale);
        return checked((ushort)((packed >> 15) & 0x1ffffu));
    }
}
