public static class Common
{
    private static bool Invert(bool flag, bool invert) => invert ? !flag : flag;

    public static bool Test(int x, int y, bool flip)
    {
        bool result = Tail.Below(x, y);
        for (int i = 0; i < 3; ++i)
        {
            if ((x & (1 << i)) != 0)
                result = Invert(result, flip);
            flip = !flip;
        }
        return result;
    }

    public static bool Band(long bits, int y, bool flip)
    {
        bool negative = bits < 0;
        long moved = Tail.Move(bits, negative, y);
        flip = flip != negative;
        return Invert(Tail.Before(moved, bits), flip);
    }

    // Only I4 in the signature, but a true Boolean local survives the loop.
    public static int Branch(int x, int y)
    {
        bool below = x < y;
        for (int i = 0; i < 3; ++i)
        {
            if (((x ^ y) & (1 << i)) == 0)
                below = !below;
            x = below ? x + i : x - i;
        }
        return below ? Tail.Add(x, y) : Tail.Add(y, ~x);
    }

    public static bool Quotient(int x, int y, int threshold) => Tail.DividesAbove(x, y, threshold);
}
