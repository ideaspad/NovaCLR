using System.Runtime.CompilerServices;

public static class Common
{
    public static sbyte Pick(sbyte value, int y, bool add)
    {
        sbyte step = Tail.Step(y);
        for (int i = 0; i < 2; ++i)
            value = unchecked((sbyte)(add ? value + step : value - step));
        return value;
    }

    public static long Mix(ulong bits, sbyte tag, bool trim)
    {
        if (trim)
            bits >>= 32;
        return (long)Tail.Shift(bits, tag) + tag;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static sbyte Ratio(int x, int y, sbyte tag)
    {
        int value = Tail.Divide(x, y) + tag;
        return checked((sbyte)value);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static nuint Width(ulong bits, sbyte tag) => checked((nuint)Tail.Pack(bits, tag));
}
