public static class Scalar
{
    public static int Top(int x, int divisor) => unchecked(Scale(x, divisor) + 1);
    public static int Scale(int x, int divisor) => Divide(unchecked(x * 3), divisor);
    public static int Divide(int x, int divisor) => x / divisor;

    public static int Mix(int x, int count)
    {
        unchecked
        {
            while (count > 0)
            {
                x = (x << 5) ^ (x >> 3) ^ (x >>> 2);
                count--;
            }
            return x;
        }
    }
}
