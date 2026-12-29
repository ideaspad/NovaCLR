namespace Linked;

public static class Root
{
    public static int Evaluate(int x) => unchecked(Middle.Evaluate(x) - 3);
    public static int Builtin(int x) => Middle.Builtin(x);
    public static int Combine(int x, int y) =>
        unchecked(Middle.Evaluate(x) + Middle.Evaluate(y));
}

public static class RootInit
{
    private static readonly int Value;
    static RootInit() => Value = MiddleInit.Read(7);
    public static int Read(int x) => Value + x;
}

public static class RootFailure
{
    private static readonly int Value;
    static RootFailure() => Value = MiddleFailure.Read(1);
    public static int Read(int x) => Value + x;
}

public static class RootGate
{
    public static int Choose(int x) => x == 0 ? 42 : MiddleFailure.Read(x);
}

public static class GenericCaller
{
    public static int Echo(int x) => MiddleGeneric.Echo<int>(x);
    public static int Constrained(int x) => MiddleGeneric.Constrained<int>(x);
    public static int Pick(int x, int y) => MiddleGeneric.Pick<int>(x, y);
    public static int Sum(int x, int y) => MiddleGeneric.Sum<int>(x, y);
    public static int Repeated(int x, int y) => MiddleGeneric.Identity<int>(x) - MiddleGeneric.Identity<int>(y);
    public static int Unsupported(int x) => MiddleGeneric.Named<string>(x);
    public static int Three(int x) => MiddleGeneric.Three<int>(x, x, x);
    public static int Initialized(int x) => GenericState.Read<int>(x);
    public static int Rotate(int x, int y) => MiddleGeneric.Rotate<int, int>(x, 5, y, x & 7);
    public static int Last(int x, int y) =>
        MiddleGeneric.Last<int, int, int, int, int, int, int, int>(x, y, 1, 2, 3, 4, 5, 6);
    public static int Pair(int x, int y) => MiddleGeneric.Pair<int, int>(x, y);
    public static int First(int x, int y) => MiddleGeneric.First<int, int>(x, y);
    public static int PairCached(int x, int y) =>
        unchecked(MiddleGeneric.ForwardTwo<int, int>(x) - MiddleGeneric.Echo<int>(y));
    public static int Mixed(int x) => MiddleGeneric.NamedPair<int, string>(x);
    public static int TooMany(int x) =>
        MiddleGeneric.TooMany<int, int, int, int, int, int, int, int, int>(x);
    public static int Nine(int x) => MiddleGeneric.Nine<int>(x, x, x, x, x, x, x, x, x);
    public static int LocalSwap(int x, int y) => MiddleGeneric.LocalSwap<int, int>(x, y);
    public static int SeedSum(int x, int y) => unchecked(x + MiddleGeneric.Seed<int>() + LocalSeed<int>() - y);
    public static int LocalSeed<T>() => MiddleGeneric.Seed<T>();
    public static T Countdown<T>(T x, T y, int n) =>
        n == 0 ? MiddleGeneric.Pick<T>(x, y) : Countdown<T>(y, x, n - 1);
    public static int Recurse(int x, int y) => Countdown<int>(x, y, x & 7);
    public static int InvalidLocal(int x) => MiddleGeneric.InvalidLocal<int>(x);
    public static int InvalidType(int x) => MiddleGeneric.InvalidType<int>(x);
}

public static class RootBoundary
{
    public static int Abs(int x) => MiddleBoundary.Abs(x);
    public static int Log2(int x) => MiddleBoundary.Log2(x);
}
