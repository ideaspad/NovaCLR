using System.Runtime.CompilerServices;

#if LEFT
namespace Left;
#else
namespace Right;
#endif

public static class Side
{
#if LEFT
    private const int Offset = 9;
    private const byte Tag = 128;
    private const ushort Mask = 0x80ff;
#else
    private const int Offset = -11;
    private const byte Tag = 255;
    private const ushort Mask = 0xff00;
#endif

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static byte Map(int x, int y, bool add)
    {
        int result = Common.Pick(unchecked((byte)x), y, add) + Offset;
        return checked((byte)result);
    }

    public static ushort Mix(ulong bits, bool trim) => Common.Mix(bits, Tag, trim);
    public static ushort Ratio(int x, int y) => Common.Ratio(x, y, Mask);
    public static byte Width(ulong bits) => Common.Width(bits, Mask);
    public static byte Byte(byte value) => value;
    public static ushort Small(ushort x, long y) => unchecked((ushort)(x + y));
    public static long Signed(short x, long y) => x + y;
    public static ushort Character(char c, ushort y) => unchecked((ushort)(c + y));
}
