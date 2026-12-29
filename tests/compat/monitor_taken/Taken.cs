using System;
using System.Threading;

public static class Taken
{
    sealed class Flag { public bool Value; }
    static readonly object Gate = new object();
    static readonly Flag Report = new Flag();

    static void Forward(object gate, ref bool taken)
    {
        GC.Collect();
        Monitor.TryEnter(gate, ref taken);
        GC.Collect();
    }

    static int Check(object gate, bool taken)
    {
        if (!taken) return Monitor.IsEntered(gate) ? -1 : 0;
        if (!Monitor.IsEntered(gate)) return -2;
        Monitor.Exit(gate);
        return Monitor.IsEntered(gate) ? 2 : 1;
    }

    public static int Local(int value)
    {
        bool first = false, second = false;
        Monitor.Enter(Gate, ref first);
        Monitor.TryEnter(Gate, ref second);
        return Check(Gate, second) * 10 + Check(Gate, first);
    }

    public static int Handoff(int value)
    {
        bool first = false, second = false;
        Forward(Gate, ref first);
        Forward(Gate, ref second);
        return Check(Gate, second) * 10 + Check(Gate, first);
    }

    public static int Field(int value)
    {
        var flag = new Flag();
        Monitor.Enter(Gate, ref flag.Value);
        GC.Collect();
        return Check(Gate, flag.Value);
    }

    public static int Owner(int value)
    {
        var flag = new Flag();
        Forward(flag, ref flag.Value);
        return Check(flag, flag.Value);
    }

    public static int Invalid(int value)
    {
        var flag = new Flag();
        flag.Value = true;
        try
        {
            if (value == 0) Monitor.Enter(null, ref flag.Value);
            else if (value < 0) Monitor.TryEnter(Gate, -2, ref flag.Value);
            else Forward(Gate, ref flag.Value);
            return -1;
        }
        catch (ArgumentException e)
        {
            return e.ParamName == "lockTaken" && flag.Value && !Monitor.IsEntered(Gate) ? 1 : -2;
        }
    }

    public static int Null(int value)
    {
        bool taken = false;
        try
        {
            if (value == 0) Monitor.Enter(null, ref taken);
            else if (value < 0) Monitor.TryEnter(null, -2, ref taken);
            else Forward(null, ref taken);
            return -1;
        }
        catch (ArgumentNullException e)
        {
            return e.ParamName == null && !taken ? 1 : -2;
        }
    }

    public static int Integer(int value)
    {
        var flag = new Flag();
        try
        {
            Monitor.TryEnter(Gate, value, ref flag.Value);
            return Check(Gate, flag.Value);
        }
        catch (ArgumentOutOfRangeException)
        {
            return !flag.Value && !Monitor.IsEntered(Gate) ? 3 : -1;
        }
    }

    // No strong reference to the Flag remains on the caller stack.
    static int Borrow(ref bool flag)
    {
        Forward(Gate, ref flag);
        return Check(Gate, flag);
    }

    public static int Interior(int value)
    {
        return Borrow(ref new Flag().Value);
    }

    static void Redirect(object gate, ref bool taken, in bool readOnly, out bool fresh)
    {
        Monitor.TryEnter(gate, ref taken);
        fresh = false;
    }

    public static int Bound(int value)
    {
        bool flag = false;
        bool other = false;
        Redirect(Gate, ref flag, in other, out bool fresh);
        return other || fresh ? -1 : Check(Gate, flag);
    }

    public static int Interval(int value)
    {
        var flag = new Flag();
        try
        {
            Monitor.TryEnter(Gate, new TimeSpan((long)value * 10000), ref flag.Value);
            return Check(Gate, flag.Value);
        }
        catch (ArgumentOutOfRangeException e)
        {
            return !flag.Value && !Monitor.IsEntered(Gate) && e.ParamName == "timeout" ? 3 : -1;
        }
    }

    public static int Acquire(int value)
    {
        Report.Value = false;
        Monitor.Enter(Gate, ref Report.Value);
        return State(0);
    }

    public static int Probe(int value)
    {
        Report.Value = false;
        if (value == 0) Forward(Gate, ref Report.Value);
        else Monitor.TryEnter(Gate, 0, ref Report.Value);
        return Check(Gate, Report.Value);
    }

    public static int State(int value)
    {
        GC.Collect();
        return (Report.Value ? 2 : 0) + (Monitor.IsEntered(Gate) ? 1 : 0);
    }

    public static int Bad(int value)
    {
        Report.Value = true;
        Forward(Gate, ref Report.Value);
        return -1;
    }

    public static int Release(int value)
    {
        Report.Value = false;
        Monitor.Exit(Gate);
        return State(0);
    }
}
