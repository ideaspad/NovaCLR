public static class MixedKernel
{
    private static void Shift(ref int key, ref long wide, ref float single, ref double precise)
    {
        key = (key & 7) + 1;
        wide += ((long)key << 33) + key;
        single += key;
        precise += key;
    }

    public static int AsInt(int key, long wide, float single, double precise)
    {
        Shift(ref key, ref wide, ref single, ref precise);
        return key + (int)(wide >> 32) * 17 + (int)((precise - single) * 16);
    }

    public static long AsLong(int key, long wide, float single, double precise)
    {
        long copy = wide;
        Shift(ref key, ref copy, ref single, ref precise);
        return (copy + key) ^ ((long)((precise - single) * 16) << 36);
    }

    private static float Round(int key, in long wide, float single, double precise) =>
        ((float)(wide + key) - 4611686018427387904f) / 549755813888f + (float)(precise - single);

    public static float AsSingle(int key, long wide, float single, double precise) =>
        Round(key, in wide, single, precise);

    private static void Split(long input, out long copy, ref float single, ref double precise)
    {
        copy = input + 3;
        single += 1f;
        precise += 1d;
    }

    public static double AsDouble(int key, long wide, float single, double precise)
    {
        Split(wide, out long copy, ref single, ref precise);
        return precise - single + (copy >> 32) + (key & 7) / 16d;
    }

    private static void Update(ref ulong wide, ref double precise, float single, int key)
    {
        wide += (ulong)(key & 7);
        precise -= single;
    }

    public static long Unsigned(int key, long wide, float single, double precise)
    {
        ulong copy = (ulong)wide | (1UL << 63);
        Update(ref copy, ref precise, single, key);
        return (long)(copy >> 32) ^ ((long)(precise * 16) << 32) ^ (uint)copy;
    }

    public static int Plain(int key, long wide, float single, double precise) =>
        key ^ (int)(wide >> 32) ^ (int)((precise - single) * 16);
}
