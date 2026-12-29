using System;
using System.Threading;

public static class Durations
{
    private sealed class Flag { public bool Value; }
    static readonly object Gate = new object();
    static readonly Flag Report = new Flag();

    public static int Quick(int timeout) =>
        Monitor.TryEnter(Gate, new TimeSpan((long)timeout * 10000)) ? 1 : 0;

    public static int Try(int timeout)
    {
        Report.Value = false;
        Monitor.TryEnter(Gate, new TimeSpan((long)timeout * 10000), ref Report.Value);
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

    public static int Plain(int value)
    {
        try
        {
            int success = Quick(value);
            int state = State(0);
            if (success == 1) Release(0);
            return success == 1 && state == 1 && State(0) == 0 ? 1 : -1;
        }
        catch (ArgumentOutOfRangeException error)
        {
            return error.ParamName == "timeout" && (long)error.ActualValue == value && State(0) == 0 ? 3 : -2;
        }
    }

    public static int Field(int value)
    {
        try
        {
            int success = Try(value);
            int state = State(0);
            if (success == 1) Release(0);
            return success == 1 && state == 3 && State(0) == 0 ? 1 : -1;
        }
        catch (ArgumentOutOfRangeException error)
        {
            return error.ParamName == "timeout" && (long)error.ActualValue == value && State(0) == 0 ? 3 : -2;
        }
    }

    public static int Boundary(int value)
    {
        long ticks = value == 0 ? -19999L : value == 1 ? -20000L : value == -1 ? 21474836479999L :
                     value < 0 ? 21474836480000L : 9999L;
        bool taken = false;
        try
        {
            Monitor.TryEnter(Gate, new TimeSpan(ticks), ref taken);
            int state = State(0);
            if (taken) Monitor.Exit(Gate);
            return taken && state == 1 && !Monitor.IsEntered(Gate) ? 1 : -1;
        }
        catch (ArgumentOutOfRangeException error)
        {
            long expected = value == 1 ? -2L : 2147483648L;
            return !taken && error.ParamName == "timeout" && (long)error.ActualValue == expected ? 3 : -2;
        }
    }

    // Near Int64 limits, converting ticks through Double and truncating after
    // the division need not agree with a direct integer division.
    public static int Rounded(int value)
    {
        long ticks = value == 0 ? long.MaxValue : value == 1 ? long.MinValue :
                     value < 0 ? -9223372036854769999L : 9223372036854769999L;
        try
        {
            bool taken = Monitor.TryEnter(Gate, new TimeSpan(ticks));
            if (taken) Monitor.Exit(Gate);
            return -1;
        }
        catch (ArgumentOutOfRangeException error)
        {
            long expected = ticks < 0 ? -922337203685477L : 922337203685477L;
            GC.Collect();
            return error.ParamName == "timeout" && (long)error.ActualValue == expected && State(0) == 0 ? 3 : -2;
        }
    }

    public static int Order(int value)
    {
        bool taken = value != 0;
        long ticks = value < 0 ? -20000L : value > 1 ? 21474836480000L : 0;
        try
        {
            Monitor.TryEnter(null, new TimeSpan(ticks), ref taken);
            return -1;
        }
        catch (ArgumentOutOfRangeException error)
        {
            return taken && error.ParamName == "timeout" && (long)error.ActualValue == ticks / 10000 ? 3 : -2;
        }
        catch (ArgumentNullException error)
        {
            return !taken && error.ParamName == null ? 2 : -3;
        }
        catch (ArgumentException error)
        {
            return taken && error.ParamName == "lockTaken" ? 4 : -4;
        }
    }

    public static int Recover(int value)
    {
        Monitor.Enter(Gate);
        var report = new Flag();
        int result;
        try
        {
            Monitor.TryEnter(Gate, new TimeSpan(value < 0 ? -20000L : 21474836480000L), ref report.Value);
            result = -1;
        }
        catch (ArgumentOutOfRangeException error)
        {
            GC.Collect();
            result = !report.Value && error.ParamName == "timeout" && Monitor.IsEntered(Gate) ? 5 : -2;
        }
        Monitor.TryEnter(Gate, new TimeSpan(-9999L), ref report.Value);
        if (report.Value) Monitor.Exit(Gate);
        bool outer = Monitor.IsEntered(Gate);
        Monitor.Exit(Gate);
        return report.Value && outer && !Monitor.IsEntered(Gate) ? result : -3;
    }
}
