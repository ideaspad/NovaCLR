#nullable disable
using System;

public static class DomainValueCases
{
    public static int Missing(int x)
    {
        bool? value = AppDomain.CurrentDomain.IsCompatibilitySwitchSet("NovaCLR.DomainValues.Unknown");
        if (value.HasValue || value.GetValueOrDefault() || !value.GetValueOrDefault(true)) return 1;
        try { return value.Value ? 2 : 3; }
        catch (InvalidOperationException) { return x ^ 19; }
    }

    public static int Overrides(int x)
    {
        const string key = "NovaCLR.DomainValues.Override";
        var domain = AppDomain.CurrentDomain;
        domain.SetData(key, "false");
        AppContext.SetSwitch(key, true);
        bool? enabled = domain.IsCompatibilitySwitchSet(key);
        AppContext.SetSwitch(key, false);
        bool? disabled = domain.IsCompatibilitySwitchSet(key);
        bool? other = domain.IsCompatibilitySwitchSet("novaclr.domainvalues.override");
        if (!enabled.HasValue || !enabled.Value || disabled.GetValueOrDefault(true)) return 1;
        if (other.HasValue || !disabled.HasValue || disabled.Value) return 2;
        return x ^ 71;
    }

    public static int DomainData(int x)
    {
        const string key = "NovaCLR.DomainValues.Data";
        var domain = AppDomain.CurrentDomain;
        domain.SetData(key, " \tTrUe  ");
        bool? yes = domain.IsCompatibilitySwitchSet(key);
        domain.SetData(key, "FALSE");
        bool? no = domain.IsCompatibilitySwitchSet(key);
        domain.SetData(key, "1");
        bool? invalid = domain.IsCompatibilitySwitchSet(key);
        domain.SetData(key, null);
        bool? removed = domain.IsCompatibilitySwitchSet(key);
        if (!yes.GetValueOrDefault() || no.GetValueOrDefault(true)) return 1;
        if (invalid.HasValue || removed.HasValue) return 2;
        return x ^ 43;
    }

    public static int InvalidNames(int x)
    {
        var domain = AppDomain.CurrentDomain;
        int result = 0;
        try { _ = domain.IsCompatibilitySwitchSet(null); }
        catch (ArgumentNullException ex) { if (ex.ParamName == "switchName") result |= 1; }
        try { _ = domain.IsCompatibilitySwitchSet(""); }
        catch (ArgumentException ex) { if (ex.ParamName == "switchName") result |= 2; }
        try { AppContext.SetSwitch(null, true); }
        catch (ArgumentNullException ex) { if (ex.ParamName == "switchName") result |= 4; }
        try { AppContext.SetSwitch("", false); }
        catch (ArgumentException ex) { if (ex.ParamName == "switchName") result |= 8; }
        return x ^ result;
    }

    public static int ProcessClock(int x)
    {
        var domain = AppDomain.CurrentDomain;
        TimeSpan start = domain.MonitoringTotalProcessorTime;
        int result = x;
        for (int i = 0; i < 30; ++i) result = unchecked(result * 31 + i);
        TimeSpan end = domain.MonitoringTotalProcessorTime;
        // A short run can complete inside one process clock quantum.
        if (start.Ticks < 0 || end.Ticks < start.Ticks) return 1;
        if (end.TotalMilliseconds != (double)end.Ticks / 10000.0) return 2;
        if (end.TotalSeconds != (double)end.Ticks / 10000000.0) return 3;
        return result;
    }
}
