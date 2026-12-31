namespace Sample;

public static class Calls
{
    public static int Offset(int x) => x + 5;
    public static int Twice(int x) => Offset(Offset(x));
    public static int Remote(int x) => Upstream.Counter.Scale(x) + 2;
    public static int Sum(int n) => n == 0 ? 0 : n + Sum(n - 1);

    // Match the short names in KernelCases, but use another definition and
    // deliberately consume the closed instances in a different order.
    private static class State<T>
    {
        internal static int Count;
    }

    private static int Bump<T>() => ++State<T>.Count;
    public static int Isolated(int _) => 10 * Bump<uint>() + Bump<int>() + Bump<uint>();

    internal static int Starts;
    public static int Initialized(int x) => x == 0 ? Starts : Once.Read() + 100 * Starts;

    private static int writes;
    public static int Writes(int _) => writes;
    public static int Pending(int x)
    {
        ++writes;
        return Remote(x);
    }

    private static int Spin(int _) { while (true) { } }
    public static int ReadOnly(int x) => Spin(x);
    public static int AfterWrite(int x)
    {
        ++writes;
        return Spin(x);
    }
}

internal static class Once
{
    private static int value;

    static Once()
    {
        ++Calls.Starts;
        value = 40;
        value = Read() + 2;
    }

    internal static int Read() => value;
}
