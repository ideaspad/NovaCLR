namespace Chain;

public class Stable
{
#if NEIGHBOR
    public static int Step(int value) => value ^ 109;
#else
    public static int Step(int value) => value ^ 41;
#endif
    public static U Echo<U>(U value) where U : struct => value;
    public static int RequireClass<U>(int value) where U : class => unchecked(value + 11);
}

public class Root<T>
{
    public static T Echo(T value) => value;
    public static T Pair<U>(T left, U marker, T right, int gate) => (gate & 1) == 0 ? left : right;
    public static int Near(int value) => unchecked(value - 31);
}
