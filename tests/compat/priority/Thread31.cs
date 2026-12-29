using System;
using System.Threading;

public static class Thread31Cases
{
    public static int TakenArgument(int x)
    {
        object gate = new object();
        bool held = true;
        try { Monitor.Enter(gate, ref held); }
        catch (ArgumentException e)
        {
            if (e.ParamName == "lockTaken") x ^= 1;
            if (e.Message == "Argument must be initialized to false (Parameter 'lockTaken')") x ^= 2;
        }
        try { Monitor.TryEnter(null, -2, ref held); }
        catch (ArgumentException e)
        {
            if (e.ParamName == "lockTaken") x ^= 4;
        }
        return held && !Monitor.IsEntered(gate) ? x : 0;
    }

    public static int NullArguments(int x)
    {
        try { Monitor.Enter(null); }
        catch (ArgumentNullException e) { if (e.ParamName == null) x ^= 1; }
        try { Monitor.Pulse(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "obj") x ^= 2; }
        try { Monitor.PulseAll(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "obj") x ^= 4; }
        try { Monitor.IsEntered(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "obj") x ^= 8; }
        try { Monitor.Wait(null, 0); }
        catch (ArgumentNullException e) { if (e.ParamName == "obj") x ^= 16; }
        try { Monitor.Exit(null); }
        catch (ArgumentNullException e) { if (e.ParamName == null) x ^= 32; }
        return x;
    }

    public static int InvalidTimeout(int x)
    {
        int timeout = x < -1 ? x : -2;
        object gate = new object();
        try { Monitor.Wait(gate, timeout); }
        catch (ArgumentOutOfRangeException e)
        {
            if (e.ParamName == "millisecondsTimeout") x ^= 1;
            if ((int)e.ActualValue == timeout) x ^= 2;
        }
        try { Monitor.TryEnter(gate, timeout); }
        catch (ArgumentOutOfRangeException e)
        {
            if (e.ParamName == null) x ^= 4;
            if ((int)e.ActualValue == timeout) x ^= 8;
        }
        return x;
    }

    public static int SpanTimeout(int x)
    {
        try { Monitor.TryEnter(new object(), TimeSpan.MaxValue); }
        catch (ArgumentOutOfRangeException e)
        {
            if (e.ParamName == "timeout") x ^= 1;
            if ((long)e.ActualValue == 922337203685477L) x ^= 2;
        }
        try { Monitor.Wait(null, TimeSpan.MinValue); }
        catch (ArgumentOutOfRangeException e)
        {
            if (e.ParamName == "timeout") x ^= 4;
            if ((long)e.ActualValue == -922337203685477L) x ^= 8;
        }
        return x;
    }
}
