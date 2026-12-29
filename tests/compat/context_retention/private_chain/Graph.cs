using System.Runtime.CompilerServices;

#if READER
public static class Reader
{
    public static int Read(int n) => n ^ Tail.Snapshot;
}
#elif STUB
public static class Head
{
    public static int Cross(int n) => n;
}
#else
#if HEAD
public static class Head
#elif BRIDGE
public static class Bridge
#else
public static class Tail
#endif
{
    private static int runs, seed, reads;

    public static int Peek(int n) => n ^ (runs * 1000000 + seed * 1000 + reads);

    public static int Read(int n)
    {
        ++reads;
        return Peek(n);
    }

#if HEAD
    public static int Cross(int n) => seed * 10 + n;
#elif BRIDGE
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Forward(int n) => Tail.Cross(n);

    public static int Cross(int n) => seed * 100 + Forward(n);
#else
    public static int Snapshot;

    public static int Cross(long n) => -1;
    public static int Cross(int n)
    {
#if CALL_FAULT
        return n / (runs - 1);
#else
        return seed + n;
#endif
    }
#endif

    [ModuleInitializer]
    public static void Start()
    {
        ++runs;
#if HEAD
        seed = 3;
        seed = Bridge.Cross(5);
#elif BRIDGE
        seed = 2;
#else
#if DENIED
        System.GC.Collect();
#endif
        seed = Head.Cross(7);
        Snapshot = seed;
#if MODULE_FAULT
        seed = 11 / (runs - 1);
#endif
#endif
    }
}
#endif
