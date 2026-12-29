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
    public static bool Check(int x, int y) => Common.Test(x, y, x < Offset);
    public static bool Match(long bits, int y) => Common.Band(bits, y, bits < Offset);
    public static int Measure(int x, int y) => Common.Branch(x ^ Offset, y);
    public static bool Ratio(int x, int y) => Common.Quotient(x, y, Offset);
    public static bool ByteTest(byte x, int y) => Common.Test(x, y, true);
    public static bool ByteWide(byte x, long y) => Common.Band(y, x, true);
    public static char Character(int x) => unchecked((char)x);
}
