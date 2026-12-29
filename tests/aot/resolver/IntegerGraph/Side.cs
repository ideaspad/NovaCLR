#if LEFT
namespace Left;
#else
namespace Right;
#endif

public static class Side
{
    // Same tokens and signatures, different method bodies in the two assemblies.
#if LEFT
    private const int Offset = 17;
#else
    private const int Offset = -23;
#endif

    public static int Step(int x, int y) => unchecked(x / y + Offset);
    public static long Twist(long bits, int y) => checked(bits * y) ^ Offset;
    public static int Enter(int x, int y) => unchecked(Common.Pivot(x, y) + Step(x, y - 2));
    public static long Pass(long bits, int y) => Common.Wrap(bits, y) ^ Offset;
    public static int Initialized(int x) => State.Value(x);
    public static int Generic(int x) => Open<int>.Value(x);
    public static int Narrow(byte x) => x;
}

public static class State
{
    static State() { }
    public static int Value(int x) => x;
}

public static class Open<T>
{
    public static int Value(int x) => x;
}
