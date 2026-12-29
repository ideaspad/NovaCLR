using System;
using System.Diagnostics;

public static class Diagnostic31Cases
{
    public static int Enablement(int value)
    {
        var left = new BooleanSwitch("left", "local");
        var right = new BooleanSwitch("left", null);
        int initial = left.Enabled ? 1 : 0;
        left.Enabled = value < 0;
        var alias = left;
        int mask = (alias.Enabled ? 2 : 0) | (right.Enabled ? 4 : 0);
        alias.Enabled = !alias.Enabled;
        return initial | mask | (left.Enabled ? 8 : 0);
    }

    public static int Threshold(int value)
    {
        var trace = new TraceSwitch("details", null);
        int initial = (int)trace.Level;
        trace.Level = (TraceLevel)((uint)value % 5);
        return initial + (int)trace.Level * 16 + (trace.TraceError ? 1 : 0)
            + (trace.TraceWarning ? 2 : 0) + (trace.TraceInfo ? 4 : 0)
            + (trace.TraceVerbose ? 8 : 0);
    }

    public static int InvalidLevel(int value)
    {
        var trace = new TraceSwitch("details", "local");
        trace.Level = TraceLevel.Warning;
        try
        {
            trace.Level = (TraceLevel)(value < 0 ? -1 : 5);
            return -1;
        }
        catch (ArgumentOutOfRangeException) { return 10 + (int)trace.Level; }
        catch (ArgumentException) { return 20 + (int)trace.Level; }
    }

    public static int Source(int value)
    {
        var source = new SourceSwitch("local");
        int mask = source.ShouldTrace(TraceEventType.Critical) ? 1 : 0;
        source.Level = (SourceLevels)value;
        if (source.ShouldTrace(TraceEventType.Start)) mask |= 2;
        if (source.ShouldTrace(TraceEventType.Error | TraceEventType.Critical)) mask |= 4;
        if (source.ShouldTrace((TraceEventType)0)) mask |= 8;
        source.Level = SourceLevels.Warning | SourceLevels.ActivityTracing;
        if (source.ShouldTrace(TraceEventType.Transfer)) mask |= 16;
        if (source.ShouldTrace(TraceEventType.Information)) mask |= 32;
        return mask ^ (int)source.Level;
    }
}
