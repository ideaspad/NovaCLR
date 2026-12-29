using System.Threading;

public static class FlowBoundary
{
    private sealed class Holder
    {
        public AsyncLocal<int> Key;
        public ExecutionContext Saved;
    }

    private static Holder slot;

    public static int Publish(int x)
    {
        var key = new AsyncLocal<int>();
        key.Value = x;
        slot = new Holder { Key = key, Saved = ExecutionContext.Capture() };
        return slot.Key.Value;
    }

    public static int OldKey(int x)
    {
        var fresh = new AsyncLocal<int>();
        fresh.Value = x ^ 71;
        System.GC.Collect();
        return slot.Key.Value;
    }

    public static int OldSnapshot(int x)
    {
        var fresh = new AsyncLocal<int>();
        fresh.Value = x ^ 43;
        System.GC.Collect();
        ExecutionContext.Restore(slot.Saved);
        return fresh.Value;
    }

    public static int Rewrite(int x)
    {
        var key = new AsyncLocal<int>();
        key.Value = x;
        slot.Key = key;
        slot.Saved = ExecutionContext.Capture();
        System.GC.Collect();
        if (slot.Saved != ExecutionContext.Capture()) return ~x;
        int result = slot.Key.Value;
        slot.Key = null;
        slot.Saved = null;
        return slot.Key == null && slot.Saved == null ? result : ~result;
    }

    private sealed class Physical
    {
        public ThreadLocal<int> Key;
    }

    public static int PhysicalKey(int x)
    {
        var h = new Physical { Key = new ThreadLocal<int>() };
        h.Key.Value = x;
        return h.Key.Value;
    }

    private sealed class Wide
    {
        public AsyncLocal<long> Key;
    }

    public static int LongKey(int x)
    {
        var h = new Wide { Key = null };
        return h.Key == null ? x : ~x;
    }

    private static AsyncLocal<int> global;

    public static int DirectStatic(int x)
    {
        global = new AsyncLocal<int>();
        global.Value = x;
        return global.Value;
    }

    private static void Set(ref AsyncLocal<int> key) => key = new AsyncLocal<int>();

    public static int ByRef(int x)
    {
        var instance = new Holder();
        Set(ref instance.Key);
        instance.Key.Value = x;
        return instance.Key.Value;
    }

    private static AsyncLocal<int> ReturnLocal() => new AsyncLocal<int>();

    public static int Return(int x) => ReturnLocal().Value ^ x;
}
