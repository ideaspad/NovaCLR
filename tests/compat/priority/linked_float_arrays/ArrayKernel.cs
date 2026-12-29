public static class ArrayKernel
{
    public static void Negate(ref float a, ref double b)
    {
        a = -a;
        b = -b;
    }

    public static void Echo(ref float a, in float previousA, ref double b, in double previousB)
    {
        a += 1f;
        b -= 0.25d;
        a += previousA;
        b += previousB;
    }

    public static void Split(in float a, in double b, out float nextA, out double nextB)
    {
        nextA = a + 1f;
        nextB = b + 1d + (nextA - a);
    }

    public static int Observe(in float a, in double b) => (int)((b - a) * 16);

    public static int WriteThenDivide(ref float a, ref double b, int divisor)
    {
        a += 2.5f;
        b -= 1.125d;
        return 42 / divisor;
    }

    public static int Forward(ref float a, ref double b, int divisor) =>
        WriteThenDivide(ref a, ref b, divisor);
}
