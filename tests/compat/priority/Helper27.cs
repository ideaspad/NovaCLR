#pragma warning disable SYSLIB0004
using System;
using System.Runtime.CompilerServices;

public static class Helper27Cases
{
    private sealed class Counter
    {
        public int State;

        public void Run(object data)
        {
            State = unchecked(State * 3 + (data == null ? 1 : 4));
        }

        public void Fail(object data)
        {
            State = unchecked(State + 11);
            throw new InvalidOperationException();
        }

        public void Finish(object data, bool failed)
        {
            State = unchecked(State * 7 + (failed ? 2 : 5) + (data == null ? 0 : 13));
        }
    }

    public static int Direct(int x)
    {
        var target = new Counter { State = x };
        var work = new RuntimeHelpers.TryCode(target.Run);
        var cleanup = new RuntimeHelpers.CleanupCode(target.Finish);
        work.Invoke(target);
        cleanup.Invoke(target, x < 0);
        return target.State;
    }

    public static int Success(int x)
    {
        var target = new Counter { State = x };
        RuntimeHelpers.ExecuteCodeWithGuaranteedCleanup(target.Run, target.Finish, target);
        return target.State;
    }

    public static int Unwind(int x)
    {
        var target = new Counter { State = x };
        try
        {
            RuntimeHelpers.ExecuteCodeWithGuaranteedCleanup(target.Fail, target.Finish, null);
        }
        catch (InvalidOperationException)
        {
            return target.State;
        }
        return ~x;
    }

    public static int TryAsync(int x)
    {
        var target = new Counter { State = x };
        var work = new RuntimeHelpers.TryCode(target.Run);
        try { work.BeginInvoke(target, null, null); }
        catch (PlatformNotSupportedException) { x ^= 1; }
        try { work.EndInvoke(null); }
        catch (PlatformNotSupportedException) { x ^= 2; }
        return x ^ target.State;
    }

    public static int CleanupAsync(int x)
    {
        var target = new Counter { State = x };
        var cleanup = new RuntimeHelpers.CleanupCode(target.Finish);
        try { cleanup.BeginInvoke(target, true, null, null); }
        catch (PlatformNotSupportedException) { x ^= 4; }
        try { cleanup.EndInvoke(null); }
        catch (PlatformNotSupportedException) { x ^= 8; }
        return x ^ target.State;
    }
}
