public static class Tail
{
    public static bool Below(int x, int y) => x < y;
    public static bool Before(long x, long y) => (ulong)x < (ulong)y;
    public static int Add(int x, int y) => unchecked(x + y);
    public static long Move(long bits, bool up, int y)
    {
        up = y < 0 ? !up : up;
        long change = (long)y << 4;
        return up ? checked(bits - change) : checked(bits + change);
    }
    public static bool DividesAbove(int x, int y, int threshold) => x / y > threshold;
}
