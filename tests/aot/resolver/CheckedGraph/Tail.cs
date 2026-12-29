using System.Runtime.CompilerServices;

public static class Tail
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static sbyte Step(int value) => checked((sbyte)value);

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static sbyte Shift(ulong bits, sbyte tag)
    {
        ulong value = bits ^ (uint)(tag & 31);
        return checked((sbyte)value);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Divide(int x, int y) => x / y;

    public static ulong Pack(ulong bits, sbyte tag) => bits ^ unchecked((byte)tag);
}
