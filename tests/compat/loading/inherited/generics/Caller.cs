using Chain;

public class LocalArgument { }

public static class GenericEntry
{
    public static int FixedEcho(int x) => Fixed.Echo(x);
    public static int FixedPair(int x) => Fixed.Pair<uint>(x, 2, unchecked(-x), x);
    public static int Reordered(int x) => Projected<uint, int>.Echo(x);
    public static int ReorderedPair(int x) => Projected<uint, int>.Pair<uint>(x, 3, unchecked(-x), x);
    public static int Nearest(int x) => Projected<uint, int>.Near(x);
    public static int ErasedStep(int x) => Erased<int>.Step(x);
    public static int ErasedMethod(int x) => Erased<int>.Echo<int>(x);
    public static int NamedStep(int x) => Erased<LocalArgument>.Step(x);
    public static int NamedMethod(int x) => Erased<LocalArgument>.Echo<int>(x);
    public static int OwnerConstraint(int x) => Restricted<int>.Step(x);
    public static int MethodConstraint(int x) => Erased<int>.RequireClass<int>(x);
    public static int Neighbor(int x) => Stable.Step(x);
    public static int Control(int x) => Direct.Control(x);

    private static int Inner<T>(int x, T tag) => Projected<T, int>.Pair<T>(x, tag, unchecked(-x), x);
    public static int Composite(int x) => unchecked(Inner<int>(x, 4) + Inner<uint>(x, 5));
}
