using System;
using System.Threading;

public static class MonitorEdges
{
    sealed class Flag { public bool Value; }

    static readonly object Gate = new object();
    static readonly Flag Report = new Flag();

    public static int Enter(int value)
    {
        Report.Value = false;
        Monitor.Enter(Gate, ref Report.Value);
        return Report.Value ? 1 : 0;
    }

    public static int Try(int value)
    {
        Report.Value = false;
        Monitor.TryEnter(Gate, ref Report.Value);
        return Report.Value ? 1 : 0;
    }

    public static int Plain(int value)
    {
        Monitor.Enter(Gate);
        return 1;
    }

    public static int Quick(int value)
    {
        return Monitor.TryEnter(Gate) ? 1 : 0;
    }

    public static int State(int value)
    {
        GC.Collect();
        return (Monitor.IsEntered(Gate) ? 1 : 0) + (Report.Value ? 2 : 0);
    }

    public static int Clear(int value)
    {
        Report.Value = false;
        return State(0);
    }

    public static int Release(int value)
    {
        Monitor.Exit(Gate);
        return Clear(0);
    }

    public static int Invalid(int value)
    {
        Report.Value = true;
        Monitor.TryEnter(Gate, ref Report.Value);
        return -1;
    }

    public static int Reentrant(int value)
    {
        var gate = new object();
        Monitor.Enter(gate);
        bool nested = Monitor.TryEnter(gate);
        if (nested) Monitor.Exit(gate);
        if (!Monitor.IsEntered(gate)) return -1;
        Monitor.Exit(gate);
        return nested && !Monitor.IsEntered(gate) ? 1 : 0;
    }

    public static int NullName(int value)
    {
        try
        {
            if (value < 0) Monitor.Enter(null);
            else if (value == 0) return Monitor.IsEntered(null) ? -1 : -2;
            else return Monitor.TryEnter(null) ? -3 : -4;
            return -5;
        }
        catch (ArgumentNullException error)
        {
            return error.ParamName == null ? 1 : error.ParamName == "obj" ? 2 : -6;
        }
    }

    public static int SameThread(int value)
    {
        var gate = Thread.CurrentThread;
        bool taken = false;
        Monitor.TryEnter(gate, ref taken);
        GC.Collect();
        int state = Monitor.IsEntered(Thread.CurrentThread) ? 1 : 0;
        if (taken) Monitor.Exit(gate);
        return state + (Monitor.IsEntered(gate) ? 2 : 0);
    }

    public static int ArrayOwner(int value)
    {
        var gate = new int[1];
        bool taken = false;
        Monitor.Enter(gate, ref taken);
        GC.Collect();
        bool inside = Monitor.IsEntered(gate);
        if (taken) Monitor.Exit(gate);
        return inside && !Monitor.IsEntered(gate) ? 1 : 0;
    }
}
