using System;
using System.Threading;

public static class ExitCases
{
    private sealed class Flag { public bool Value; }
    static readonly object Gate = new object();
    static readonly Flag Report = new Flag();

    public static int State(int unused)
    {
        GC.Collect();
        return (Monitor.IsEntered(Gate) ? 1 : 0) + (Report.Value ? 2 : 0);
    }

    public static int Enter(int mode)
    {
        Report.Value = false;
        if (mode == 0) Monitor.Enter(Gate);
        else Monitor.Enter(Gate, ref Report.Value);
        return State(0);
    }

    public static int Leave(int unused)
    {
        Monitor.Exit(Gate);
        Report.Value = false;
        return State(0);
    }

    public static int BadOwner(int unused)
    {
        try
        {
            Monitor.Exit(Gate);
            return -1;
        }
        catch (SynchronizationLockException)
        {
            return Monitor.IsEntered(Gate) ? -2 : 7;
        }
    }

    public static int Probe(int unused)
    {
        if (!Monitor.TryEnter(Gate)) return 0;
        Monitor.Exit(Gate);
        return 1;
    }

    public static int Recursive(int value)
    {
        int first = Enter(0);
        int second = Enter(1);
        if (value < 0) Monitor.Enter(Gate);
        int before = State(0);
        if (value < 0) Monitor.Exit(Gate);
        int middle = Leave(0);
        int end = Leave(0);
        return first == 1 && second == 3 && before == 3 && middle == 1 && end == 0 ? 1 : -1;
    }

    public static int Ownership(int value)
    {
        int before = BadOwner(0);
        Monitor.Enter(Gate);
        try
        {
            Monitor.Exit(value < 0 ? new object() : null);
            return -1;
        }
        catch (ArgumentNullException error)
        {
            if (value < 0 || error.ParamName != null) return -2;
        }
        catch (SynchronizationLockException)
        {
            if (value >= 0) return -3;
        }
        finally
        {
            Monitor.Exit(Gate);
        }
        return before == 7 && BadOwner(0) == 7 && Probe(0) == 1 ? 2 : -4;
    }

    static int Critical(int value)
    {
        lock (Gate)
        {
            if (value < 0) throw new InvalidOperationException();
            return State(0);
        }
    }

    public static int Unwind(int value)
    {
        int result = 0;
        lock (Gate)
        {
            try
            {
                result = Critical(value);
            }
            catch (InvalidOperationException)
            {
                GC.Collect();
                result = 2;
            }
            if (!Monitor.IsEntered(Gate)) return -1;
        }
        return State(0) == 0 && Probe(0) == 1 ? result + 2 : -2;
    }

    public static int Reliable(int value)
    {
        Report.Value = value != 0;
        Monitor.Enter(Gate);
        int result;
        try
        {
            Monitor.Enter(value < 0 ? null : Gate, ref Report.Value);
            result = 5;
            if (Report.Value) Monitor.Exit(Gate);
        }
        catch (ArgumentException error)
        {
            result = error.ParamName == "lockTaken" ? 6 : -1;
        }
        bool held = Monitor.IsEntered(Gate);
        bool published = Report.Value;
        int end = Leave(0);
        return held && published && end == 0 ? result : -2;
    }

    public static int Finally(int value)
    {
        bool taken = false;
        int result = 0;
        try
        {
            try
            {
                Monitor.Enter(value == 0 ? null : Gate, ref taken);
                if (value < 0) throw new InvalidOperationException();
                result = 7;
            }
            finally
            {
                GC.Collect();
                if (taken) Monitor.Exit(Gate);
            }
        }
        catch (ArgumentNullException)
        {
            result = !taken ? 8 : -1;
        }
        catch (InvalidOperationException)
        {
            result = taken ? 9 : -2;
        }
        return State(0) == 0 && BadOwner(0) == 7 ? result : -3;
    }

    public static int Alias(int value)
    {
        object gate = value < 0 ? new int[1] : new object();
        bool taken = false;
        Monitor.Enter(gate, ref taken);
        int result;
        try
        {
            Monitor.Enter(gate);
            Monitor.Exit(gate);
            GC.Collect();
            result = taken && Monitor.IsEntered(gate) ? 10 : -1;
        }
        finally
        {
            if (taken) Monitor.Exit(gate);
        }
        return Monitor.IsEntered(gate) ? -2 : result;
    }
}
