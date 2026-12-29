using System.Runtime.CompilerServices;

#if FIRST
namespace First;
#elif SECOND
namespace Second;
#else
namespace Third;
#endif

public static class State
{
    public static int Runs, Calls, Stage, Snapshot;

#if FIRST || STUB
    public static int Sample(int n)
    {
        ++Calls;
        return Stage * 10 + n;
    }
#elif SECOND
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Forward(int n) => Third.State.Sample(n) + 1;

    public static int Sample(int n)
    {
        ++Calls;
        return Stage * 100 + Forward(n);
    }
#else
    // A same-name, same-arity overload must never be selected by position.
    public static int Sample(long n) => 999;
    public static int Sample(int n)
    {
        ++Calls;
#if CALL_FAULT
        return 17 / (Calls - 1);
#elif DENIED
        System.GC.Collect();
        return n;
#else
        return Stage * 10 + n;
#endif
    }
#endif
}

#if !STUB
public static class Bootstrap
{
#if FIRST
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int StartChain() => Second.State.Sample(5);
#elif !SECOND
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int CompleteChain() => First.State.Sample(7);
#endif

    [ModuleInitializer]
    public static void Start()
    {
        ++State.Runs;
#if FIRST
        State.Stage = 1;
        State.Snapshot = StartChain();
        State.Stage = 4;
#elif SECOND
        State.Stage = 2;
#else
        State.Stage = 3;
        State.Snapshot = CompleteChain();
#if MODULE_FAULT
        State.Stage = 17 / (State.Runs - 1);
#endif
#endif
    }
}
#endif
