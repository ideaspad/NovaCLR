using System.Runtime.CompilerServices;

public static class Tail
{
    public static float SingleCore(float a, float b)
    {
        if (b == 128.0f)
        {
            float sub = 1.401298e-45f * 8.0f;
            return (sub * 1e38f) * 1e9f + a;
        }
        if (a == 16777216.0f)
            return ((a + 1.0f) - a) + b;
        if (a < 0.0f)
            return a % b;
        return a / b;
    }

    public static double DoubleCore(double a, double b)
    {
        if (b == 128.0)
        {
            double sub = 4.9406564584124654e-324 * 4.0;
            return (sub * 1e308) * 1e18 + a;
        }
        if (b == 256.0)
        {
            ulong raw = 0x8000008000000001ul;
            float single = (float)raw;
            return ((double)single - 9223372036854775808.0) / 1073741824.0 + a;
        }
        if (a < 0.0)
            return a % b;
        return (a / b) * 1.25 - 0.5;
    }

    public static int Unordered(double a, double b)
    {
        int mask = 0;
        if (a == b) mask |= 1;
        if (a != b) mask |= 2;
        if (a < b) mask |= 4;
        if (a <= b) mask |= 8;
        if (a > b) mask |= 16;
        if (a >= b) mask |= 32;
        if (!(a < b)) mask |= 64;
        if (!(a <= b)) mask |= 128;
        if (!(a > b)) mask |= 256;
        if (!(a >= b)) mask |= 512;
        if (a == 0.0 && (1.0 / a) > 0.0) mask |= 1024;
        if (b == 0.0 && (1.0 / b) > 0.0) mask |= 2048;
        return mask;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static nuint PackNative(double v) => checked((nuint)v);
}
