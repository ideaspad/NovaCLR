#nullable disable
#pragma warning disable CS0618, SYSLIB0024
using System;

public static class AppDomainCases
{
    public static int Current(int x)
    {
        AppDomain domain = AppDomain.CurrentDomain;
        if (domain != AppDomain.CurrentDomain || !domain.IsDefaultAppDomain()) return -1;
        if (domain.IsFinalizingForUnload() || domain.ShadowCopyFiles) return -2;
        if (!domain.IsFullyTrusted || !domain.IsHomogenous) return -3;
        if (domain.RelativeSearchPath != null || domain.DynamicDirectory != null) return -4;
        if (domain.FriendlyName.Length == 0) return -5;
        return x ^ domain.Id;
    }

    public static int Setup(int x)
    {
        AppDomain domain = AppDomain.CurrentDomain;
        AppDomainSetup setup = domain.SetupInformation;
        if (setup == null || setup == domain.SetupInformation) return -1;
        return setup.TargetFrameworkName == ".NETCoreApp,Version=v10.0" ? x : -2;
    }

    public static int Data(int x)
    {
        AppDomain d = AppDomain.CurrentDomain;
        d.SetData("novaclr.key", x);
        d.SetData("NOVACLR.KEY", ~x);
        int a = (int)AppDomain.CurrentDomain.GetData("novaclr.key");
        int b = (int)d.GetData("NOVACLR.KEY");
        d.SetData("novaclr.key", null);
        if (d.GetData("novaclr.key") != null || d.GetData("novaclr.unknown") != null) return -1;
        return unchecked(a + b * 3);
    }

    private static void StoreArray(int x)
    {
        int[] values = new int[1];
        AppDomain.CurrentDomain.SetData("", values);
        values[0] = x;
    }

    public static int Replace(int x)
    {
        AppDomain d = AppDomain.CurrentDomain;
        StoreArray(x);
        // The helper frame has gone. Only the domain retains this array.
        GC.Collect();
        int first = ((int[])d.GetData(""))[0];
        d.SetData("", "abc");
        int length = ((string)d.GetData("")).Length;
        d.SetData("", null);
        return first ^ length;
    }

    public static int NullKey(int x)
    {
        AppDomain d = AppDomain.CurrentDomain;
        try { d.SetData(null, null); }
        catch (ArgumentNullException) { x ^= 3; }
        try { d.GetData(null); }
        catch (ArgumentNullException) { x ^= 5; }
        return x;
    }

    public static int Isolation(int x)
    {
        try { AppDomain.CreateDomain(null); }
        catch (ArgumentNullException) { x ^= 1; }
        try { AppDomain.CreateDomain(""); }
        catch (PlatformNotSupportedException) { x ^= 2; }
        try { AppDomain.Unload(null); }
        catch (ArgumentNullException) { x ^= 4; }
        try { AppDomain.Unload(AppDomain.CurrentDomain); }
        catch (CannotUnloadAppDomainException) { x ^= 8; }
        return x;
    }

    public static int Policy(int x)
    {
        AppDomain d = AppDomain.CurrentDomain;
        try { d.ApplyPolicy(null); }
        catch (ArgumentNullException) { x ^= 5; }
        try { d.ApplyPolicy(""); }
        catch (ArgumentException) { x ^= 8; }
        return d.ApplyPolicy("Nova, Version=1.0.0.0") == "Nova, Version=1.0.0.0" ? x : 7;
    }

    public static int Legacy(int x)
    {
        AppDomain d = AppDomain.CurrentDomain;
        d.AppendPrivatePath("virtual");
        d.ClearPrivatePath();
        d.ClearShadowCopyPath();
        d.SetCachePath(null);
        d.SetDynamicBase(null);
        d.SetShadowCopyFiles();
        d.SetShadowCopyPath(null);
        return d.ShadowCopyFiles || d.DynamicDirectory != null || d.RelativeSearchPath != null ? 0 : x;
    }

    public static int Monitoring(int x)
    {
        try { AppDomain.MonitoringIsEnabled = false; }
        catch (ArgumentException) { x ^= 35; }
        AppDomain.MonitoringIsEnabled = true;
        return AppDomain.MonitoringIsEnabled ? x : -1;
    }
}
