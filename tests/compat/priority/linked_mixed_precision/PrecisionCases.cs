public static class PrecisionCases
{
    // Single rounds the odd integers around 2^24, double keeps the fractional part.
    private const float Single = 16777216f;
    private const double Precise = 16777216.25d;
    private const long Word = 0x0000000300000005L;

    public static int IntResult(int x) => MixedKernel.AsInt(x, Word + x, Single, Precise);

    public static int LongResult(int x)
    {
        long result = MixedKernel.AsLong(x, Word + x, Single, Precise);
        return (int)(result >> 32) ^ (int)result;
    }

    // One signed unit either side of this exact I8 midpoint is lost by an I8 -> R8 -> R4 conversion.
    public static int SingleResult(int x) =>
        (int)(MixedKernel.AsSingle(x, 4611686293305294848L, Single, Precise) * 16f);

    public static int DoubleResult(int x) =>
        (int)(MixedKernel.AsDouble(x, Word + x, Single, Precise) * 16d);

    public static int UnsignedLocal(int x)
    {
        long result = MixedKernel.Unsigned(x, Word + x, Single, Precise);
        return (int)(result >> 32) ^ (int)result;
    }

    public static int ByValue(int x) => MixedKernel.Plain(x, Word + x, Single, Precise);

    public static int Local(int x) => x ^ 0x13572468;
}
