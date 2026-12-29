using System.Runtime.CompilerServices;

public static class Tail
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static ushort Step(int value) => checked((ushort)value);

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static ushort Shift(ulong bits, byte tag)
    {
        ulong value = bits ^ ((ulong)tag << 8);
        return checked((ushort)value);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Divide(int x, int y) => x / y;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static nuint Pack(ulong bits, ushort mask) => checked((nuint)(bits ^ mask));
}
