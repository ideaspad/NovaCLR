namespace Linked;

public static class Middle
{
    public static int Evaluate(int x) => unchecked(Leaf.Evaluate(x) + 7);
    public static int Builtin(int x) => Leaf.Builtin(x);
    public static int Twice(int x) => x + x;
}

public static class MiddleInit
{
    private static readonly int Value;
    static MiddleInit() => Value = LeafInit.Read(5);
    public static int Read(int x) => Value + x;
}

public static class MiddleFailure
{
    private static readonly int Value;
    static MiddleFailure() => Value = LeafInit.Read(int.MaxValue);
    public static int Read(int x) => Value + x;
}

public static class MiddleGeneric
{
    public static T Echo<T>(T x) => LeafGeneric.Echo<T>(x);
    public static T Constrained<T>(T x) where T : struct => LeafGeneric.Constrained<T>(x);
    public static T Pick<T>(T x, T y) => LeafGeneric.Pick<T>(y, x);
    public static int Sum<T>(int x, int y) => LeafGeneric.Sum<T>(x, y);
    public static int Named<T>(int x) => x;
    public static T Identity<T>(T x) => x;
    public static int Three<T>(int x, int y, int z) => x - y + z;

    public static T Rotate<T, U>(T x, U tag, T y, int rounds) =>
        LeafGeneric.Rotate<U, T>(tag, x, y, rounds);
    public static A Last<A, B, C, D, E, F, G, H>(A a, B b, C c, D d, E e, F f, G g, H h) =>
        LeafGeneric.Last<H, G, F, E, D, C, B, A>(h, g, f, e, d, c, b, a);
    public static U Pair<T, U>(T x, U y) where T : struct where U : struct =>
        LeafGeneric.Pair<T, U>(x, y);
    public static T First<T, U>(T x, U y) => LeafGeneric.First<T, U>(x, y);
    public static U ForwardTwo<T, U>(U x) => LeafGeneric.Echo<U>(x);
    public static int NamedPair<T, U>(int x) => x;
    public static int TooMany<A, B, C, D, E, F, G, H, I>(int x) => x;
    public static T Nine<T>(T a, T b, T c, T d, T e, T f, T g, T h, T i) => i;
    public static T LocalSwap<T, U>(T x, T y) where T : struct =>
        LocalHelper.Choose<U, T>(x, y);
    public static int Seed<T>() => 23;
    public static int InvalidLocal<T>(int x) => LocalHelper.Hidden<T>(x);
    public static int InvalidType<T>(int x) => LocalHelper.Named<string>(x);
}

public static class LocalHelper
{
    public static B Choose<A, B>(B x, B y) where B : struct => LeafGeneric.Pick<B>(y, x);
    internal static int Hidden<T>(int x) => x;
    public static int Named<T>(int x) => x;
}

public static class GenericState
{
    private static readonly int Value;
    static GenericState() => Value = LeafGeneric.Pick<int>(2, 6);
    public static int Read<T>(int x) => LeafGeneric.Sum<T>(x, Value);
}

public static class MiddleBoundary
{
    public static int Abs(int x) => LeafBoundary.Abs(x);
    public static int Log2(int x) => LeafBoundary.Log2(x);
}
