using System.Runtime.CompilerServices;

public static class Tail
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static char Step(int value) => checked((char)value);

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static short Shift(ulong bits, char tag)
    {
        ulong value = bits ^ (ulong)(tag >> 1);
        return checked((short)value);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Divide(int x, int y) => x / y;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static nuint Pack(ulong bits, short mask) =>
        checked((nuint)(bits ^ (ulong)(uint)(mask + 32768)));
}
