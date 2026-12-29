#if LEFT
namespace Left;
#else
namespace Right;
#endif

public static class Side
{
#if LEFT
    private const int Offset = 17;
#else
    private const int Offset = -23;
#endif

    public static nuint Map(nuint key, int value, bool flip) => Common.Pick(key, value ^ Offset, flip);
    public static nint Mix(nint key, long bits, bool flip) => Common.Mix(key, bits + Offset, flip);
    public static nuint Ratio(int x, int y) => Common.Ratio(x, y) + (uint)(x ^ Offset);
    public static nuint Byte(byte x) => x;
    public static long Small(ushort x, long y) => x + y;
}
