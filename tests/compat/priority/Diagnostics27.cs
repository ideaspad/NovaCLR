using System;
using System.Diagnostics;
using System.Diagnostics.Metrics;

// Never start an activity, subscribe a listener, or access the ambient activity.
public static class Diagnostics27Cases
{
    public static int InitialActivity(int x)
    {
        var a = new Activity("root");
        if (a.Id != null || a.Parent != null || a.ParentId != null || a.RootId != null) return 11;
        if (a.IsStopped || a.HasRemoteParent || a.Recorded || !a.IsAllDataRequested) return 12;
        return x ^ a.OperationName.Length ^ (a.DisplayName.Length * 17) ^ (int)a.Kind ^ (int)a.IdFormat;
    }

    public static int Display(int x)
    {
        var a = new Activity(null);
        var b = new Activity("second");
        var target = (x & 1) == 0 ? a : b;
        target.DisplayName = "alias";
        target.TraceStateString = "test=abc";
        int mask = (a.TraceStateString == null ? 1 : 2) + (b.TraceStateString == null ? 4 : 8);
        target.TraceStateString = null;
        return mask ^ a.OperationName.Length ^ (b.DisplayName.Length * 7) ^ (a.DisplayName.Length * 13);
    }

    public static int InvalidDisplay(int x)
    {
        var a = new Activity("operation");
        try { a.DisplayName = null; return x; }
        catch (ArgumentNullException e) { return x ^ e.ParamName.Length ^ a.DisplayName.Length; }
    }

    public static int Status(int x)
    {
        var a = new Activity("status");
        if (a.Status != ActivityStatusCode.Unset || a.StatusDescription != null) return 11;
        if (a.SetStatus(ActivityStatusCode.Error, "failure") != a) return 12;
        int mask = a.StatusDescription.Length * 7 + (int)a.Status;
        a.SetStatus((x & 1) == 0 ? ActivityStatusCode.Ok : ActivityStatusCode.Unset, "ignored");
        return mask ^ (int)a.Status ^ (a.StatusDescription == null ? 13 : 14);
    }

    public static int Flags(int x)
    {
        var a = new Activity("flags");
        a.IsAllDataRequested = (x & 2) == 0;
        a.ActivityTraceFlags = (ActivityTraceFlags)(x & 255);
        a.SetIdFormat((x & 1) == 0 ? ActivityIdFormat.W3C : ActivityIdFormat.Hierarchical);
        return (int)a.ActivityTraceFlags ^ (a.Recorded ? 1024 : 0) ^
               (a.IsAllDataRequested ? 512 : 0) ^ ((int)a.IdFormat << 12);
    }

    public static int Baggage(int x)
    {
        var a = new Activity("local");
        var b = new Activity("other");
        a.AddBaggage("key", "one").AddBaggage("key", "two-two");
        int value = a.GetBaggageItem("key").Length;
        a.SetBaggage("key", "changed!");
        value += a.GetBaggageItem("key").Length * 11;
        a.SetBaggage("key", null);
        value += a.GetBaggageItem("key").Length * 17;
        if (b.GetBaggageItem("key") != null || a.GetBaggageItem("KEY") != null) return 99;
        a.AddBaggage(null, "sample");
        return x ^ value ^ a.GetBaggageItem(null).Length;
    }

    public static int SourceOptions(int x)
    {
        var o = new ActivitySourceOptions("name");
        if (o.Version != "" || o.TelemetrySchemaUrl != null) return 11;
        o.Name = "renamed";
        o.Version = "1.0";
        o.TelemetrySchemaUrl = "urn:sample";
        return x ^ o.Name.Length ^ (o.Version.Length * 13) ^ o.TelemetrySchemaUrl.Length;
    }

    public static int Meter(int x)
    {
        var o = new MeterOptions("meter");
        if (o.Version != null || o.TelemetrySchemaUrl != null) return 12;
        o.Name = "test";
        o.Version = "v1";
        o.TelemetrySchemaUrl = "urn:metrics";
        return x ^ (o.Name.Length * 17) ^ o.Version.Length ^ o.TelemetrySchemaUrl.Length;
    }

    public static int InvalidMeter(int x)
    {
        try { _ = new MeterOptions(null); return x; }
        catch (ArgumentNullException e) { return x ^ e.ParamName.Length; }
    }

    public static int InvalidSource(int x)
    {
        try { _ = new ActivitySourceOptions(null); return x; }
        catch (ArgumentNullException e) { return x ^ e.ParamName.Length; }
    }
}
