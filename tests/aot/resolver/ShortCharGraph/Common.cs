using System.Runtime.CompilerServices;

public static class Common
{
    public static short Pick(short value, int y, bool add)
    {
        char step = Tail.Step(y);
        for (int i = 0; i < 2; ++i)
            value = unchecked((short)(add ? value + step : value - step));
        return value;
    }

    public static short Mix(ulong bits, char tag, bool trim)
    {
        if (trim)
            bits >>= 32;
        else if ((uint)bits == 1)
            bits &= 65535;
        return Tail.Shift(bits, tag);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static short Ratio(int x, int y, short mask)
    {
        int result = Tail.Divide(x, y) + mask;
        return checked((short)result);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static char Width(ulong bits, short mask)
    {
        nuint value = Tail.Pack(bits, mask);
        return checked((char)((value >> 15) & 0x1ffff));
    }
}
