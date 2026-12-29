using System;
using System.Diagnostics;
using System.Diagnostics.Metrics;
using System.Runtime.Versioning;

public static class Diagnostic32Cases
{
    public static int BooleanDefaults(int x)
    {
        var item = new BooleanSwitch("local", null, x < 0 ? "true" : "0");
        int mask = item.Enabled ? 1 : 0;
        item.Enabled = false;
        if (item.Value == "true") mask |= 2;
        item.Value = " -1 ";
        if (item.Enabled && item.Description == "" && item.DisplayName == "local") mask |= 4;
        item.Refresh();
        if (item.Enabled && item.Value == item.DefaultValue) mask |= 8;
        var args = new InitializingSwitchEventArgs(item);
        return mask | (args.Switch.DefaultValue == "0" ? 16 : 0);
    }

    public static int TraceDefaults(int x)
    {
        var item = new TraceSwitch(null, "info", x == 0 ? " warning " : "Verbose");
        int mask = item.TraceVerbose ? 1 : 0;
        if (item.DisplayName == "" && item.Description == "info") mask |= 2;
        item.Value = "999";
        if (item.TraceVerbose && item.Value == "Verbose") mask |= 4;
        item.Value = "-1";
        if (!item.TraceError && item.Value == "Off") mask |= 8;
        item.Refresh();
        return mask + (int)item.Level * 16;
    }

    public static int InvalidSwitch(int x)
    {
        var item = new SourceSwitch("source", "Error,ActivityTracing");
        int mask = item.ShouldTrace(TraceEventType.Stop) ? 1 : 0;
        try { item.Value = x < 0 ? "missing" : ""; }
        catch (ArgumentException) { mask |= 2; }
        if (item.ShouldTrace(TraceEventType.Critical)) mask |= 4;
        item.Value = "warning";
        if (item.Level == SourceLevels.Warning && item.Value == "warning") mask |= 8;
        try { _ = new BooleanSwitch("b", "d", "bad").Enabled; }
        catch (FormatException) { mask |= 16; }
        try { _ = new TraceSwitch("t", "d", "9999999999999").Value; }
        catch (OverflowException) { mask |= 32; }
        return mask;
    }

    public static int Configuration(int x)
    {
        var source = new TraceSource("config", SourceLevels.Warning | SourceLevels.ActivityTracing);
        var args = new InitializingTraceSourceEventArgs(source);
        var before = args.TraceSource.Switch;
        int mask = before.Level == source.DefaultLevel && before.DisplayName == source.Name ? 1 : 0;
        if (before.DefaultValue == "Warning, ActivityTracing") mask |= 2;
        var other = new TraceSource("other");
        source.Switch = other.Switch;
        other.Switch.Level = (SourceLevels)x;
        if (source.Switch.Level == (SourceLevels)x && before.Level == source.DefaultLevel) mask |= 4;
        try { source.Switch = null; }
        catch (ArgumentNullException e) { if (e.ParamName == "Switch") mask |= 8; }
        source.Flush();
        source.Close();
        return mask + (source.Name == "config" ? 16 : 0);
    }

    public static int Filters(int x)
    {
        var names = new SourceFilter("local");
        var kinds = new EventTypeFilter((SourceLevels)x);
        int mask = names.ShouldTrace(null, "Local", TraceEventType.Error, 0, null, null, null, null) ? 1 : 0;
        names.Source = "Local";
        if (names.ShouldTrace(null, "Local", TraceEventType.Stop, x, null, null, null, null)) mask |= 2;
        if (kinds.ShouldTrace(null, null, TraceEventType.Error, x, null, null, null, null)) mask |= 4;
        kinds.EventType = SourceLevels.Warning;
        if (kinds.EventType == SourceLevels.Warning && names.Source == "Local") mask |= 8;
        try { names.Source = null; }
        catch (ArgumentNullException e) { if (e.ParamName == "Source") mask |= 16; }
        return mask;
    }

    public static int ActivitySourceSnapshot(int x)
    {
        var options = new ActivitySourceOptions("first") { Version = "1", TelemetrySchemaUrl = "urn:local" };
        var snapshot = new ActivitySource(options);
        options.Name = "next";
        options.Version = "2";
        options.TelemetrySchemaUrl = null;
        var other = new ActivitySource(options);
        int mask = snapshot.Name == "first" && other.Name == "next" ? 1 : 0;
        if (snapshot.Version == "1" && other.Version == "2") mask |= 2;
        if (snapshot.TelemetrySchemaUrl == "urn:local" && other.TelemetrySchemaUrl == null) mask |= 4;
        if (!snapshot.HasListeners()) mask |= 8;
        var plain = new ActivitySource("plain");
        var versioned = new ActivitySource("second", x == 0 ? null : "3");
        if (plain.Version == "" && versioned.Version == null) mask |= 16;
        snapshot.Dispose();
        plain.Dispose();
        other.Dispose();
        versioned.Dispose();
        if (snapshot.Name == "first" && !snapshot.HasListeners()) mask |= 32;
        return mask;
    }

    public static int MeterSnapshot(int x)
    {
        var options = new MeterOptions("meter") { Version = "1", TelemetrySchemaUrl = "urn:local" };
        var meter = new Meter(options);
        options.Name = "other";
        options.TelemetrySchemaUrl = "urn:changed";
        options.Version = null;
        var plain = new Meter("plain");
        var versioned = new Meter("more", x < 0 ? null : "v");
        int mask = meter.Name == "meter" && meter.Version == "1" ? 1 : 0;
        if (meter.TelemetrySchemaUrl == "urn:local") mask |= 2;
        if (plain.Version == null && versioned.Version == "v") mask |= 4;
        if (plain.TelemetrySchemaUrl == null && meter.Scope == null) mask |= 8;
        meter.Dispose();
        meter.Dispose();
        plain.Dispose();
        versioned.Dispose();
        return mask | (meter.Name == "meter" ? 16 : 0);
    }

    public static int InvalidOptions(int x)
    {
        int mask = x;
        try { _ = new ActivitySource((ActivitySourceOptions)null); }
        catch (ArgumentNullException e) { if (e.ParamName == "options") mask ^= 1; }
        try { _ = new ActivitySource((string)null); }
        catch (ArgumentNullException e) { if (e.ParamName == "name") mask ^= 2; }
        try { _ = new Meter((MeterOptions)null); }
        catch (ArgumentNullException e) { if (e.ParamName == "options") mask ^= 4; }
        try { _ = new Meter((string)null); }
        catch (ArgumentNullException e) { if (e.ParamName == "name") mask ^= 8; }
        return mask;
    }

    public static int Unsubscribed(int x)
    {
        var local = new DiagnosticListener(x == 0 ? "left" : "right");
        DiagnosticSource source = local;
        int mask = local.Name == "left" ? 1 : 0;
        if (local.IsEnabled()) mask |= 2;
        if (source.IsEnabled("work")) mask |= 4;
        if (source.IsEnabled("work", null, null)) mask |= 8;
        var activity = new Activity("local");
        source.OnActivityExport(activity, null);
        source.OnActivityImport(activity, null);
        local.Dispose();
        if (!local.IsEnabled()) mask |= 16;
        return mask;
    }

    public static int Times(int x)
    {
        var activity = new Activity("clock");
        var start = new DateTime(700000000000000000L, DateTimeKind.Utc);
        var end = new DateTime(700000000000000000L + x, DateTimeKind.Utc);
        var local = new DateTime(4000, DateTimeKind.Unspecified);
        int mask = activity.StartTimeUtc.Ticks == 0 && activity.Duration.Ticks == 0 ? 1 : 0;
        activity.SetStartTime(local);
        if (activity.StartTimeUtc.Ticks == 0) mask |= 2;
        activity.SetStartTime(start).SetEndTime(end);
        if (activity.StartTimeUtc.Kind == DateTimeKind.Utc) mask |= 4;
        if (activity.Duration.Ticks == (x > 0 ? x : 1)) mask |= 8;
        activity.SetEndTime(local);
        if (activity.Duration.Ticks == (x > 0 ? x : 1)) mask |= 16;
        activity.Stop();
        activity.Dispose();
        return mask | (!activity.IsStopped ? 32 : 0);
    }

    public static int Parent(int x)
    {
        var a = new Activity("scope");
        int mask = a.ParentId == null && a.RootId == null ? 1 : 0;
        string id = x < 0 ? "|root.child." : "simple";
        a.SetParentId("").SetParentId(id).SetParentId("ignored");
        if (a.ParentId == id) mask |= 2;
        if (a.RootId == "root") mask |= 4;
        if (a.RootId == "simple") mask |= 8;
        if (a.Source.Name == "" && a.Source.Version == "") mask |= 16;
        if (new Activity("nested").SetParentId("parent.child").RootId == "parent") mask |= 32;
        return mask;
    }

    public static int SwitchBoundaries(int x)
    {
        var level = new TraceSwitch("test", "info", "1");
        level.Level = TraceLevel.Verbose;
        int mask = level.TraceVerbose && level.TraceInfo && level.TraceWarning && level.TraceError ? 1 : 0;
        var source = new TraceSource("custom", (SourceLevels)x);
        if (source.Switch.Level == (SourceLevels)x) mask |= 2;
        try { _ = new TraceSource(""); }
        catch (ArgumentException e) { if (e.ParamName == "name") mask |= 4; }
        try { _ = new SourceFilter(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "Source") mask |= 8; }
        var filter = new SourceFilter("first");
        try { _ = filter.ShouldTrace(null, null, TraceEventType.Warning, 10, null, null, null, null); }
        catch (ArgumentNullException e) { if (e.ParamName == "source") mask |= 16; }
        return mask;
    }

    public static int W3cRoot(int x)
    {
        var a = new Activity("local").SetIdFormat(ActivityIdFormat.W3C);
        a.SetParentId("00-aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa-bbbbbbbbbbbbbbbb-01");
        if (a.RootId == "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa") x ^= 1;
        try { _ = new Activity("other").SetIdFormat(ActivityIdFormat.W3C).SetParentId("bad").RootId; }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "length") x ^= 2; }
        return x;
    }

    public static int Framework(int x)
    {
        var parsed = new FrameworkName(x == 0
            ? "  Test , Profile = Mini , Version = v01.2.3 "
            : "  Test , Version = V1.2.3, Profile = Mini ");
        var ver = new Version(1, 2, 3);
        var explicitName = new FrameworkName(" Test ", ver, " Mini ");
        int mask = parsed.FullName == "Test,Version=v1.2.3,Profile=Mini" ? 1 : 0;
        if (parsed.Identifier == "Test" && parsed.Profile == "Mini") mask |= 2;
        if (parsed.Version == ver && parsed.Version.Build == 3) mask |= 4;
        if (explicitName.ToString() == parsed.FullName) mask |= 8;
        if (explicitName == parsed && parsed.Equals(explicitName)) mask |= 16;
        if (new FrameworkName("test", ver, "Mini") != parsed) mask |= 32;
        if (new FrameworkName("Test", ver) != parsed) mask |= 64;
        return mask;
    }

    public static int FrameworkVersions(int x)
    {
        var bare = new FrameworkName("Test,Version=2.0,Version=v2.1");
        var versioned = new FrameworkName("Test", new Version(2, 1), x < 0 ? null : "  ");
        int mask = bare.Profile == "" && bare.Version.Minor == 1 ? 1 : 0;
        if (bare == versioned && bare.FullName == "Test,Version=v2.1") mask |= 2;
        FrameworkName missing = null;
        if (missing != bare && missing == null && !bare.Equals(missing)) mask |= 4;
        if (new FrameworkName(bare.ToString()) == bare) mask |= 8;
        if (new FrameworkName("Test", new Version(2, 1, 0)) != bare) mask |= 16;
        return mask;
    }

    public static int BadFramework(int x)
    {
        int mask = x;
        try { _ = new FrameworkName("Test,Profile=Small"); }
        catch (ArgumentException e) { if (e.ParamName == "frameworkName") mask ^= 1; }
        try { _ = new FrameworkName("name,Version=1.0,Key=bad"); }
        catch (ArgumentException e) { if (e.ParamName == "frameworkName") mask ^= 2; }
        try { _ = new FrameworkName("name,Version=1.Z"); }
        catch (ArgumentException e) { if (e.ParamName == "frameworkName") mask ^= 4; }
        try { _ = new FrameworkName("name", null); }
        catch (ArgumentNullException e) { if (e.ParamName == "version") mask ^= 8; }
        try { _ = new FrameworkName(" ", new Version(2, 0)); }
        catch (ArgumentException e) { if (e.ParamName == "identifier") mask ^= 16; }
        return mask;
    }
}
