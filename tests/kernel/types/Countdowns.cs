namespace Boundary;

public sealed class Walker
{
    public int Walk<T>(int n) => n == 0 ? 27 : Walk<T[]>(n - 1);
}

public sealed class Mirror<T> : INode<Reverse<T>> { }
public sealed class Reverse<T> : INode<Mirror<T>> { }

// Calls the exact public entry whose unrestricted parameter has no finite
// static proof. Each wrapper supplies its own argument on every path.
public static class Countdowns
{
    private static int writes;
    private static int Touch<T>(int x) => x - 1;
    public static int Mutual(int x) => Touch<Mirror<int>>(x) + Touch<Reverse<string>>(x);
    public static int Zero(int x) => x + Cases.MethodGrowth(0);
    public static int Instance(int x) => x + new Walker().Walk<byte>(2);
    public static int Two(int x) => x + Cases.MethodGrowth(2);
    public static int Three(int x) => x + Cases.MethodGrowth(3);
    public static int Four(int x) => x + Cases.MethodGrowth(4);
    public static int Huge(int x) => Cases.MethodGrowth(int.MaxValue);

    private static int Forward<T>(int n) => n == 0 ? 9 : Relay<T[]>(n);
    private static int Relay<U>(int n) => Forward<U>(n - 1);
    public static int Alternating(int x) => Forward<object>(3) + x;

    // A strict decrease followed by a smaller increase. The numeric result
    // exists, but proving it needs a stronger ranking than this verifier uses.
    private static int Drop<T>(int n) => n < 2 ? n : Raise<T[]>(n - 2);
    private static int Raise<T>(int n) => Drop<T>(n + 1);
    public static int Rebound(int x) => Drop<long>(3);

    private static int Hold<T>(int n, int m) => m == 0 ? n : Hold<T[]>(n, m - 1);
    public static int Equal(int x) => Hold<int>(7, 2);
    private static int Reset<T>(int n) => n == 0 ? 1 : Reset<int>(n - 1);
    public static int NoGrowth(int x) => Reset<string>(x);

    // The unknown route joins the earlier constant after the initial
    // expanding cycle has already been visited. A second verification is due.
    private static int Later(int x) => Cases.MethodGrowth(x);
    private static int Extra(int x) => Later(x);
    private static int Delayed(int x) => Extra(x);
    public static int Weak(int x) => Cases.MethodGrowth(4) + Delayed(x);
    public static int WeakFirst(int x) => Cases.MethodGrowth(x) + Cases.MethodGrowth(4);
    public static int Merged(int x) => Cases.MethodGrowth(4) + Cases.MethodGrowth(3);

    public static int BeforeUnknown(int x)
    {
        ++writes;
        return Cases.MethodGrowth(x);
    }

    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.InternalCall)]
    private static extern int Unavailable(int x);
    private static int Body<T>(int n) => n == 0 ? Unavailable(n) : Body<T[]>(n - 1);
    public static int BeforeMissing(int x)
    {
        ++writes;
        return Body<int>(3);
    }

    public static int Writes(int x) => writes;
}
