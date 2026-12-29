using System;
using System.Threading;

public static class ThreadWitness
{
    [ThreadStatic] static int visits;

    static void Advance(int delta)
    {
        visits += delta;
        throw new InvalidOperationException();
    }

    public static int Add(int delta)
    {
        int before = visits;
        try { Advance(delta); }
        catch (InvalidOperationException)
        {
            GC.Collect();
            return visits == before + delta ? visits : -1;
        }
        return -2;
    }
}

public static class IdentityProbe
{
    static int count;

    public static int Add(int delta) => count += delta;

    public static int Visit(int depth)
    {
        Thread current = Thread.CurrentThread;
        int id = current.ManagedThreadId;
#pragma warning disable CS0618 // Include the legacy API as a separate observation.
        if (id <= 0 || id != Environment.CurrentManagedThreadId || id != AppDomain.GetCurrentThreadId())
            return -1;
#pragma warning restore CS0618
        if (depth > 0 && Visit(depth - 1) != id) return -2;
        if (depth == 0) GC.Collect();
        if (!ReferenceEquals(current, Thread.CurrentThread) || current.ManagedThreadId != id) return -3;
        return id;
    }
}
