using System;
using System.Threading;

namespace Nova.Tests;

public static class MonitorCases
{
    public static int Recurse(int value)
    {
        object gate = new object();
        Monitor.Enter(gate);
        Monitor.Enter(gate);
        GC.Collect();
        Monitor.Exit(gate);
        Monitor.Exit(gate);
        return value;
    }

    public static int Taken(int value)
    {
        object gate = new object();
        bool held = false;
        Monitor.Enter(gate, ref held);
        if (!held)
            return 0;
        Monitor.Exit(gate);
        return value;
    }

    public static int Unowned(int value)
    {
        object gate = new object();
        try
        {
            Monitor.Exit(gate);
            return 0;
        }
        catch (SynchronizationLockException)
        {
            return value + 2;
        }
    }

    public static int Unwind(int value)
    {
        object gate = new object();
        Monitor.Enter(gate);
        try
        {
            try
            {
                return checked(value + 1);
            }
            finally
            {
                Monitor.Exit(gate);
            }
        }
        catch (OverflowException)
        {
            return 51;
        }
    }

    // The same #US entry occurs in both the normal and exceptional flow.
    // This deliberately tests Monitor identity across two literal loads.
    public static int Literal(int value)
    {
        const string gate = "Nova.Tests.MonitorCases.Literal";
        Monitor.Enter(gate);
        try
        {
            try
            {
                GC.Collect();
                return checked(value + 1);
            }
            finally
            {
                Monitor.Exit(gate);
            }
        }
        catch (OverflowException)
        {
            return 51;
        }
    }

    public static int Locked(int value)
    {
        object gate = new object();
        lock (gate)
        {
            return value + 1;
        }
    }

    // The callee exits through a source-level finally. Its caller still
    // owns the outer recursion level when an overflow is caught there.
    private static int ReadLocked(object gate, int value)
    {
        bool taken = false;
        try
        {
            Monitor.Enter(gate, ref taken);
            GC.Collect();
            return checked(value + 1);
        }
        finally
        {
            if (taken)
                Monitor.Exit(gate);
        }
    }

    public static int Nested(int value)
    {
        object gate = new object();
        lock (gate)
        {
            try
            {
                return ReadLocked(gate, value);
            }
            catch (OverflowException)
            {
                GC.Collect();
                return -7;
            }
        }
    }

    // No implicit unlock is allowed on return. The monitor itself is the
    // last root. The domain owner may discard it only after quiescence.
    public static int Keep(int value)
    {
        object gate = new object();
        Monitor.Enter(gate);
        Monitor.Enter(gate);
        return value;
    }

    public static int Wait(int timeout) => Monitor.Wait(new object(), timeout) ? 1 : 0;
    public static int Try(int timeout) => Monitor.TryEnter(new object(), timeout) ? 1 : 0;

    public static int Pulse(int value)
    {
        Monitor.Pulse(new object());
        return value;
    }
}
