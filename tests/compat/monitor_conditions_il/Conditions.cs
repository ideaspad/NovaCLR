using System;
using System.Threading;

public static class Conditions
{
    static readonly object Gate = new object();

    public static int State(int unused)
    {
        GC.Collect();
        return Monitor.IsEntered(Gate) ? 1 : 0;
    }

    public static int Enter(int unused)
    {
        Monitor.Enter(Gate);
        return State(0);
    }

    public static int Exit(int unused)
    {
        Monitor.Exit(Gate);
        return State(0);
    }

    public static int Wait(int milliseconds) => Monitor.Wait(Gate, milliseconds) ? 1 : 0;
    public static int Forever(int unused) => Monitor.Wait(Gate) ? 1 : 0;
    public static int Duration(int milliseconds) =>
        Monitor.Wait(Gate, new TimeSpan((long)milliseconds * 10000L), true) ? 1 : 0;

    public static int Signal(int all)
    {
        if (all == 0) Monitor.Pulse(Gate);
        else Monitor.PulseAll(Gate);
        return State(0);
    }

    public static int Probe(int unused)
    {
        if (!Monitor.TryEnter(Gate, 0)) return 0;
        Monitor.Exit(Gate);
        return 1;
    }

    public static int NoOwner(int value)
    {
        try
        {
            if (value == 0) Monitor.Pulse(Gate);
            else if (value == 1) Monitor.PulseAll(Gate);
            else if (value == -1) Monitor.Wait(Gate);
            else Monitor.Wait(Gate, value < 0 ? 0 : 5, true);
            return -1;
        }
        catch (SynchronizationLockException)
        {
            return State(0) == 0 ? 7 : -2;
        }
    }

    public static int Recursion(int value)
    {
        int first = Enter(0);
        int second = Enter(0);
        int signaled = Signal(value);
        int timed = Wait(0);
        int inner = Exit(0);
        int again = Wait(0);
        int outer = Exit(0);
        return first + second + signaled + inner == 4 && outer + timed + again == 0 ? 2 : -1;
    }

    public static int Alias(int value)
    {
        object gate = value < 0 ? new int[1] : new object();
        lock (gate)
        {
            Monitor.Pulse(gate);
            Monitor.PulseAll(gate);
            GC.Collect();
            if (Monitor.Wait(gate, 0, value > 0)) return -1;
            if (!Monitor.IsEntered(gate)) return -2;
        }
        return Monitor.IsEntered(gate) ? -3 : 3;
    }

    public static int NullOrder(int value)
    {
        try
        {
            if (value == 0) Monitor.Pulse(null);
            else if (value == 1) Monitor.PulseAll(null);
            else if (value == -1) Monitor.Wait(null);
            else Monitor.Wait(null, value);
            return -1;
        }
        catch (ArgumentNullException error)
        {
            return error.ParamName == "obj" ? 4 : -2;
        }
    }

    public static int Invalid(int value)
    {
        int timeout = value < -1 ? value : -2;
        try
        {
            Monitor.Wait(Gate, timeout);
            return -1;
        }
        catch (ArgumentOutOfRangeException error)
        {
            GC.Collect();
            return error.ParamName == "millisecondsTimeout" && (int)error.ActualValue == timeout ? 5 : -2;
        }
    }

    public static int Span(int value)
    {
        long ticks = value == 0 ? 0 : value == 1 ? 9999L : value == -1 ? -9999L :
                     value < 0 ? -20000L : 21474836480000L;
        object gate = value < -1 || value > 1 ? null : Gate;
        int result;
        lock (Gate)
        {
            try
            {
                bool signaled = value < 0 ? Monitor.Wait(gate, new TimeSpan(ticks)) :
                                          Monitor.Wait(gate, new TimeSpan(ticks), value > 0);
                result = !signaled && Monitor.IsEntered(Gate) ? 6 : -1;
            }
            catch (ArgumentOutOfRangeException error)
            {
                result = error.ParamName == "timeout" && (long)error.ActualValue == ticks / 10000L ? 8 : -2;
            }
        }
        return State(0) == 0 ? result : -3;
    }
}
