public static class NumberCases
{
    // Preserve high bits through locals, helper calls, comparisons and shifts.
    private static long FixedProduct(long a, long b) => a * b;
    private static float Blend(float from, float to, float t) => from + (to - from) * t;
    private static double Ratio(double a, double b) => a / b;

    public static int FixedPoint(int x, int y) => (int)(FixedProduct(x, y) >> 16);
    public static int Discount(int cents, int basisPoints) =>
        (int)(((long)cents * (10000L - basisPoints) + 5000L) / 10000L);
    public static int Saturate(int x, int y)
    {
        long sum = (long)x + y;
        if (sum > int.MaxValue) return int.MaxValue;
        if (sum < int.MinValue) return int.MinValue;
        return (int)sum;
    }
    public static int Pack(int x, int y)
    {
        ulong key = ((ulong)(uint)x << 32) | (uint)y;
        return (int)((~key >> 37) ^ (key & 0x6aaaaaaau));
    }
    public static int Shift(int x, int y) => (int)((-(long)x << y) >> 29);
    public static int UnsignedCompare(int x, int y) =>
        ((ulong)(uint)x << 32) > (ulong)(long)y ? 1 : 0;
    public static int SignedDivide(int x, int y) => (int)(((long)x << 32) / y);
    public static int SignedRemainder(int x, int y) => (int)(((long)x << 32) % y);
    public static int UnsignedDivide(int x, int y) => (int)(((ulong)(uint)x << 32) / (uint)y);
    public static int UnsignedRemainder(int x, int y) => (int)(((ulong)(uint)x << 32) % (uint)y);
    public static int CheckedAdd(int x, int y) => (int)checked(((long)x << 32) + y);
    public static int CheckedSubtract(int x, int y) => (int)checked(((long)x << 32) - y);
    public static int CheckedMultiply(int x, int y) => (int)checked(((long)x << 32) * y);
    public static int CheckedUnsignedAdd(int x, int y) =>
        (int)checked(((ulong)unchecked((uint)x) << 32) + unchecked((ulong)(long)y));
    public static int CheckedUnsignedSubtract(int x, int y) =>
        (int)checked(((ulong)unchecked((uint)x) << 32) - unchecked((uint)y));
    public static int CheckedUnsignedMultiply(int x, int y) =>
        (int)checked(((ulong)unchecked((uint)x) << 32) * unchecked((uint)y));
    public static int Amount(int x, int y) => checked((int)unchecked((long)x * y));
    public static int ConvertUnsigned(int x, int y) => (int)checked((ulong)unchecked((long)x - y));
    public static int ConvertSigned(int x, int y) =>
        (int)checked((long)(((ulong)unchecked((uint)x) << 32) | unchecked((uint)y)));

    public static int Interpolate(int x, int y) => (int)Blend(x, y, 0.375f);
    public static int Rate(int x, int y) => (int)(Ratio(x, y) * 1000.25);
    public static int Quantize(int x, int y) => (int)(float)((double)x + y * 0.5);
    public static int Turn(int x, int y) => (int)(((double)x - 0.75) % y);
    public static int TurnSingle(int x, int y) => (int)(((float)x - 0.75f) % y);
    public static int NarrowRatio(int x, int y) => (int)(float)((double)x / y);
    public static int Freight(int x, int y) => checked((int)((double)x * y * 1.125));
    public static int CheckedRatio(int x, int y) => (int)checked((long)((double)x / y * 4294967296.0));
    public static int UnsignedRate(int x, int y) => (int)((double)(ulong)(long)x / y);
    public static int SignOfZero(int x, int y)
    {
        double quotient = (double)x / y;
        if (quotient == 0) return 1.0 / quotient < 0 ? -1 : 1;
        return quotient > 0 ? 2 : quotient < 0 ? -2 : 0;
    }
    public static int Unordered(int x, int y)
    {
        float value = (float)x / y;
        int flags = value >= 0 ? 1 : 0;
        if (value <= 0) flags |= 2;
        if (value != 0) flags |= 4;
        return flags;
    }
    public static int SignedLimit(int x, int y)
    {
        long value = ((long)x << 32) | (uint)y;
        if (value == long.MinValue) return 1;
        return value > 0x123456789abcdefL ? 2 : 3;
    }
}
