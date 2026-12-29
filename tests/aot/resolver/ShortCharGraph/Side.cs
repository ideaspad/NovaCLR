using System.Runtime.CompilerServices;

#if LEFT
namespace Left;
#else
namespace Right;
#endif

public static class Side
{
#if LEFT
    private const int Offset = 4096;
    private const char Tag = '\u9100';
    private const short Mask = -32513;
#else
    private const int Offset = -4097;
    private const char Tag = '\uff00';
    private const short Mask = -256;
#endif

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static short Map(int x, int y, bool add)
    {
        int result = Common.Pick(unchecked((short)x), y, add) + Offset;
        return checked((short)result);
    }

    public static short Mix(ulong bits, bool trim) => Common.Mix(bits, Tag, trim);
    public static short Ratio(int x, int y) => Common.Ratio(x, y, Mask);
    public static char Width(ulong bits) => Common.Width(bits, Mask);
    public static byte Byte(byte value) => value;
    public static ushort Small(ushort x, long y) => unchecked((ushort)(x + y));
    public static float Real(int x) => x;
    public static long WideReal(double x, long y) => (long)x + y;
}
