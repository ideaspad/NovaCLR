namespace Linked;

public static class Leaf
{
#if ALTERNATIVE
    public static int Evaluate(int x, int y) => x - y;
    public static int Builtin(int x) => int.PopCount(checked(-x)) + 10;
#else
    public static int Evaluate(int x) => checked(x * 3);
    public static int Builtin(int x) => int.PopCount(checked(-x));
#endif
    public static int Twice(int x) => x + x;
}

public static class LeafInit
{
    private static readonly int Value;
    static LeafInit() => Value = Value + 17;
    public static int Read(int x) => checked(Value + x);
}

public static class Mutable
{
    private static int value;
    static Mutable() => value = 1;
    public static int Read(int x) => value + x;
}

public static class Recursive
{
    private static readonly int Value;
    private static readonly int Second;
    static Recursive()
    {
        Value = Read(3);
        Second = Read(5);
    }
    public static int Read(int x) => Value * 10 + Second + x;
}

public static class Deferred
{
    private static readonly int Value = LeafInit.Read(4);
    public static int Choose(int x) => x == 0 ? 13 : Value + x;
}

public static class DeferredFailure
{
    private static readonly int Value = LeafInit.Read(int.MaxValue);
    public static int Choose(int x) => x == 0 ? 11 : Value + x;
}

public static class RecursiveA
{
    private static readonly int Value;
    static RecursiveA() => Value = RecursiveB.Read(4);
    public static int Read(int x) => Value + x;
}

public static class RecursiveB
{
    private static readonly int Value;
    static RecursiveB() => Value = RecursiveA.Read(6);
    public static int Read(int x) => Value + x;
}

public static class LeafGeneric
{
#if ALTERNATIVE
    public static T Echo<T>(T x, T y) => y;
    public static T Constrained<T>(T x) where T : class => x;
#else
    public static T Echo<T>(T x) => x;
    public static T Constrained<T>(T x) where T : struct => x;
#endif
    public static T Pick<T>(T x, T y) => y;
    public static int Sum<T>(int x, int y) => checked(x + y);

    public static U Rotate<T, U>(T tag, U first, U second, int rounds)
    {
        U result = first;
        for (int i = 0; i < rounds; i++)
        {
            U previous = result;
            result = second;
            second = previous;
        }
        return result;
    }

    public static H Last<A, B, C, D, E, F, G, H>(A a, B b, C c, D d, E e, F f, G g, H h) => h;
#if ALTERNATIVE
    public static U Pair<T, U>(T x, U y) where T : struct where U : class => y;
    public static T First<T, U>(T x, T y) => y;
#else
    public static U Pair<T, U>(T x, U y) where T : struct where U : struct => y;
    public static T First<T, U>(T x, U y) => x;
#endif
}

public static class LeafBoundary
{
    public static int Abs(int x) => int.Abs(x);
    public static int Log2(int x) => int.Log2(x);
}
