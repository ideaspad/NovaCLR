public static class Common
{
    public static int Pivot(int x, int y)
    {
        int q = Tail.Ratio(checked(x + 1), y);
        long bits = Fold(((long)x << 32) | (uint)y, y);
        return unchecked(q + (int)(bits ^ (bits >> 32)));
    }

    private static long Fold(long bits, int y) => Tail.Roll(bits, y) ^ Tail.Ratio((int)(bits >> 32), y);
    public static long Wrap(long bits, int y) => Fold(bits, y) ^ ((long)Pivot((int)(bits >> 32), y) << 32);
}
