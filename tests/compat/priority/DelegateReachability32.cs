using System;
using System.Runtime.CompilerServices;

// Only a live publisher should keep the invocation list's targets alive.
// Separate stack frames keep the reachability tests independent of local
// variable lifetimes chosen by the optimizing compiler.
public static class DelegateReachability32Cases
{
    private sealed class Publisher
    {
        public Action<int> Changed;
        public void Notify(int value) => Changed?.Invoke(value);
        public Publisher Copy() => (Publisher)MemberwiseClone();
    }

    private sealed class Receiver
    {
        public int Factor;
        public Publisher Source;
        public void Record(int value) => total = unchecked(total * 13 + Factor * value);
        public void Throw(int value) => throw new ArgumentException();
    }

    private static int total;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Publisher Build()
    {
        var source = new Publisher();
        var left = new Receiver { Factor = 3, Source = source };
        var right = new Receiver { Factor = 7, Source = source };
        source.Changed += left.Record;
        source.Changed += right.Record;
        source.Changed += left.Record;
        source.Changed -= left.Record;
        return source;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void SetThrowing(Publisher source)
    {
        var listener = new Receiver { Factor = 9, Source = source };
        source.Changed += listener.Record;
        source.Changed += listener.Throw;
        source.Changed += listener.Record;
    }

    public static int Multicast(int x)
    {
        total = 0;
        var source = Build();
        GC.Collect();
        source.Notify(x);
        GC.Collect(0);
        source.Notify(x ^ 53);
        return total;
    }

    public static int CloneAndRemove(int x)
    {
        total = 0;
        var source = Build();
        var copy = source.Copy();
        source.Changed = null;
        GC.Collect();
        source.Notify(x + 7);
        copy.Notify(x);
        return total;
    }

    public static int Unwind(int x)
    {
        total = 0;
        var source = new Publisher();
        SetThrowing(source);
        GC.Collect();
        try { source.Notify(x); }
        catch (ArgumentException) { total += 7; }
        finally { source.Changed = null; GC.Collect(); }
        return total;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Watch(Publisher source, bool remove)
    {
        var listener = new Receiver { Source = source, Factor = 11 };
        source.Changed += listener.Record;
        if (remove) source.Changed -= listener.Record;
        return new WeakReference(listener);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Cycle() => Watch(new Publisher(), false);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference<int[]> Make(int[] data) => new WeakReference<int[]>(data);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Reset(WeakReference observer, int[] next)
    {
        observer.Target = next;
        GC.Collect();
        return observer.Target == next;
    }

    public static int ReturnedHandles(int x)
    {
        int[] data = new int[1];
        data[0] = x;
        var observer = Cycle();
        var generic = Make(data);
        if (!Reset(observer, data)) return -1;
        if (!generic.TryGetTarget(out int[] read) || read != data) return -2;
        observer.Target = null;
        GC.Collect();
        return !observer.IsAlive && generic.TryGetTarget(out read) && read == data ? data[0] ^ 29 : -3;
    }

    public static int ConditionalEdges(int x)
    {
        total = 0;
        var source = new Publisher();
        var first = Watch(source, false);
        var removed = Watch(source, true);
        var cycle = Cycle();
        GC.Collect();
        int state = (first.IsAlive ? 1 : 0) + (removed.IsAlive ? 2 : 0) + (cycle.IsAlive ? 4 : 0);
        source.Notify(x);
        return total ^ state;
    }
}
