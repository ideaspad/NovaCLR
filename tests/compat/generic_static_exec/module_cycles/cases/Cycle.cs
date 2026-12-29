using System.Runtime.CompilerServices;

#if LEFT
using Peer = Right.State;
namespace Left;
#else
#if !STUB
using Peer = Left.State;
#endif
namespace Right;
#endif

public static class State
{
    public static int Attempts, Stage, Snapshot, Calls;
    public static int Echo(int n)
    {
        ++Calls;
#if DENIED
        System.GC.Collect();
#endif
#if CALL_FAULT
        return n / (Calls - 1);
#else
        return Stage * 10 + n;
#endif
    }
}

#if !STUB
public static class After
{
    public static readonly int Snapshot;
    static After()
    {
        Snapshot = State.Stage * 100 + State.Attempts;
    }
}

public static class Bootstrap
{
    // Defer JIT resolution of the other assembly until Stage is observable.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadPeer()
    {
#if FIELDS
        return Peer.Stage;
#elif METHODS_ONLY
        return Peer.Echo(5);
#else
        return Peer.Echo(5) + Peer.Stage * 100;
#endif
    }

    [ModuleInitializer]
    public static void Begin()
    {
        ++State.Attempts;
#if LEFT
        State.Stage = 1;
#else
        State.Stage = 2;
#endif
        State.Snapshot = ReadPeer();
#if MODULE_FAULT
        State.Stage = 17 / (State.Attempts - 1);
#else
        State.Stage += 2;
#endif
    }
}
#endif
