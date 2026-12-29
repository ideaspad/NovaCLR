public static class Tail
{
    public static uint Step(uint a, uint b, bool flip) => flip ? a - b : (a >> 1) + b;
    public static long Shift(uint key, long bits, bool flip)
    {
        long change = ((long)key << 29) | key;
        return flip ? bits - change : bits + change;
    }

    public static uint Divide(int x, int y) => (uint)(x / y);
}
