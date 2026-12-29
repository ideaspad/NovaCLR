using System.Runtime.CompilerServices;

#if LEFT
namespace Left;
#else
namespace Right;
#endif

public static class Side
{
#if LEFT
    private const sbyte Offset = 105;
#else
    private const sbyte Offset = -105;
#endif

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static sbyte Map(int x, int y, bool add)
    {
        int result = Common.Pick(unchecked((sbyte)x), y, add) + Offset;
        return checked((sbyte)result);
    }

    public static long Mix(ulong bits, bool trim) => Common.Mix(bits, Offset, trim);
    public static sbyte Ratio(int x, int y) => Common.Ratio(x, y, Offset);
    public static nuint Width(ulong bits) => Common.Width(bits, Offset);
    public static int Byte(byte value) => value;
    public static long Small(ushort x, long y) => x + y;
}
