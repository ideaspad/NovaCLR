public static class Variation
{
    public static int Hash(int value, int rounds)
    {
        unchecked
        {
            for (int i = 0; i < rounds; i++)
            {
                value ^= value >>> 16;
                value *= 0x45d9f3b;
                value += (value >> 13) ^ (value << i);
            }
            return ~value;
        }
    }

    public static int Mix(int x, int y) =>
        unchecked(((uint)x > (uint)y ? -x : ~y) | (x >> y));

    public static int Zero() => 0;
}
