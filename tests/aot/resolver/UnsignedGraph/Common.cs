using System.Runtime.CompilerServices;

public static class Common
{
    public static byte Pick(byte value, int y, bool add)
    {
        ushort step = Tail.Step(y);
        for (int i = 0; i < 2; ++i)
            value = unchecked((byte)(add ? value + step : value - step));
        return value;
    }

    public static ushort Mix(ulong bits, byte tag, bool trim)
    {
        if (trim)
            bits >>= 32;
        else if ((uint)bits == 1)
            bits &= 65535;
        return Tail.Shift(bits, tag);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static ushort Ratio(int x, int y, ushort mask)
    {
        int result = Tail.Divide(x, y) + mask;
        return checked((ushort)result);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static byte Width(ulong bits, ushort mask)
    {
        nuint value = Tail.Pack(bits, mask);
        return checked((byte)((value >> 16) & 511));
    }
}
