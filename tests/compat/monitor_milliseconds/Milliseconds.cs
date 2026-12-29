using System;
using System.Threading;

public static class Milliseconds
{
    private sealed class Flag { public bool Value; }
    static readonly object Gate = new object();
    static readonly Flag Report = new Flag();

    public static int Quick(int timeout) => Monitor.TryEnter(Gate, timeout) ? 1 : 0;

    public static int Try(int timeout)
    {
        Report.Value = false;
        Monitor.TryEnter(Gate, timeout, ref Report.Value);
        return Report.Value ? 1 : 0;
    }

    public static int State(int unused)
    {
        GC.Collect();
        return (Monitor.IsEntered(Gate) ? 1 : 0) + (Report.Value ? 2 : 0);
    }

    public static int Release(int unused)
    {
        Monitor.Exit(Gate);
        Report.Value = false;
        return State(0);
    }

    public static int Plain(int timeout)
    {
        try
        {
            bool taken = Monitor.TryEnter(Gate, timeout);
            int state = State(0);
            if (taken) Release(0);
            return taken && state == 1 && State(0) == 0 ? 1 : -1;
        }
        catch (ArgumentOutOfRangeException error)
        {
            return error.ParamName == null && (int)error.ActualValue == timeout && State(0) == 0 ? 3 : -2;
        }
    }

    public static int Field(int timeout)
    {
        try
        {
            int taken = Try(timeout);
            int state = State(0);
            if (taken == 1) Release(0);
            return taken == 1 && state == 3 && State(0) == 0 ? 1 : -1;
        }
        catch (ArgumentOutOfRangeException error)
        {
            return error.ParamName == null && (int)error.ActualValue == timeout && State(0) == 0 ? 3 : -2;
        }
    }

    public static int Nested(int timeout)
    {
        Monitor.Enter(Gate);
        bool taken = false;
        int result;
        try
        {
            Monitor.TryEnter(Gate, timeout, ref taken);
            if (taken) Monitor.Exit(Gate);
            result = taken && Monitor.IsEntered(Gate) ? 1 : -1;
        }
        catch (ArgumentOutOfRangeException error)
        {
            result = !taken && Monitor.IsEntered(Gate) && (int)error.ActualValue == timeout ? 3 : -2;
        }
        Monitor.Exit(Gate);
        return !Monitor.IsEntered(Gate) ? result : -3;
    }

    public static int NullFirst(int timeout)
    {
        bool taken = false;
        try
        {
            if (timeout < 0) Monitor.TryEnter(null, timeout, ref taken);
            else taken = Monitor.TryEnter(null, -2);
            return -1;
        }
        catch (ArgumentNullException error)
        {
            return !taken && error.ParamName == null ? 2 : -2;
        }
    }

    public static int InvalidFirst(int timeout)
    {
        bool taken = true;
        try
        {
            Monitor.TryEnter(timeout < 0 ? null : Gate, timeout, ref taken);
            return -1;
        }
        catch (ArgumentException error)
        {
            return taken && error.ParamName == "lockTaken" && State(0) == 0 ? 4 : -2;
        }
    }

    public static int Limits(int timeout)
    {
        int edge = timeout < 0 ? -2 : -1;
        return 10 * Plain(edge) + Field(edge);
    }
}
