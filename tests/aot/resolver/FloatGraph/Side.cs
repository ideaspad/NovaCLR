#pragma warning disable CS1718
using System.Runtime.CompilerServices;

#if LEFT
namespace Left;
#else
namespace Right;
#endif

public static class Side
{
#if LEFT
    private const float BiasF = 1.5f;
    private const double BiasD = 0.5;
    private const float Scale = 2.0f;
#else
    private const float BiasF = -1.5f;
    private const double BiasD = -0.5;
    private const float Scale = 4.0f;
#endif

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int SingleOp(int x, int y)
    {
        float raw = Common.SingleFlow((float)x, (float)y, x == 0 && y > 0);
        if (raw == 0.0f)
            return (1.0f / raw) > 0.0f ? (int)(BiasF * 100.0f) : -(int)(BiasF * 100.0f);
        if (raw != raw && x == 0 && y == 0)
            return (int)(BiasF * 10.0f) + ((raw < 0.0f ? 1 : 0) + (!(raw < 0.0f) ? 2 : 0) + (!(raw > 0.0f) ? 4 : 0));
        return checked((int)(raw + BiasF));
    }

    public static long DoubleOp(double a, float b) => Common.DoubleFlow(a + BiasD, b, b < 0.0f);
    public static uint Compare(double a, float b) => Common.Compare(a, b, BiasD);
    public static ushort NativeCast(double a) => Common.NativeNarrow(a, Scale);
    public static int Obj(object o) => o == null ? 0 : 1;
}
