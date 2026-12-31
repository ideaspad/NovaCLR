namespace Upstream;

public static class Audit
{
    internal static int Starts;
    public static int Read(int _) => Starts;
}

public static class Counter
{
    static Counter() => ++Audit.Starts;
    public static int Scale(int value) => Tail.Transform(value);
}

internal static class Tail
{
    // Same assembly name, identity, layout and IL length in both builds.
#if MOVED
    internal static int Transform(int value) => value * 3 - 2;
#else
    internal static int Transform(int value) => value * 3 - 1;
#endif
}
