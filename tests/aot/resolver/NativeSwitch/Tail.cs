public static class Tail
{
    public static nuint Step(nuint a, nuint b, bool flip) => flip ? a - b : (a >> 1) + b;
    // Keep both result words alive on Wasm32. The caller feeds the high
    // word back to a native switch selector during its second iteration.
    public static long Shift(nint key, long bits, bool flip)
    {
        long change = ((long)key << 29) | (uint)key;
        return flip ? bits - change : bits + change;
    }

    public static nuint Divide(int x, int y)
    {
        int quotient = x / y;
        if (quotient > 0)
            return checked((nuint)((ulong)(uint)quotient << 16));
        return (nuint)(uint)quotient;
    }
}
