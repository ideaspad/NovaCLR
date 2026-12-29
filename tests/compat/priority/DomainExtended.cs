#nullable disable
#pragma warning disable CS0618, SYSLIB0003, SYSLIB0024
using System;
using System.Runtime.Loader;
using System.Security.Principal;

internal sealed class DerivedLoader : AssemblyLoadContext
{
    public DerivedLoader() : base() { }
    public DerivedLoader(int collectible) : base(collectible != 0) { }

    public int Fallback()
    {
        return base.Load(null) == null && base.LoadUnmanagedDll(null) == 0 &&
               base.LoadUnmanagedDll("missing.dll") == 0 ? 1 : 0;
    }

    public int CheckPath(string path)
    {
        try { base.LoadUnmanagedDllFromPath(path); }
        catch (ArgumentNullException e) { return e.ParamName == "unmanagedDllPath" ? 1 : -1; }
        catch (ArgumentException e) { return e.ParamName == "unmanagedDllPath" ? 2 : -2; }
        return 0;
    }
}

public static class DomainExtendedCases
{
    public static int Derived(int x)
    {
        var fixedLoader = new DerivedLoader();
        if (fixedLoader.Name != null || fixedLoader.IsCollectible) return -1;
        try { fixedLoader.Unload(); return -2; }
        catch (InvalidOperationException) { }
        var loader = new DerivedLoader(1);
        if (!loader.IsCollectible || loader.Name != null) return -3;
        GC.Collect();
        if (loader.Fallback() != 1) return -4;
        int flags = loader.CheckPath(null) | loader.CheckPath("relative.dll");
        loader.Unload();
        return x ^ flags;
    }

    public static int DomainPolicy(int x)
    {
        var domain = AppDomain.CurrentDomain;
        domain.SetPrincipalPolicy(PrincipalPolicy.UnauthenticatedPrincipal);
        domain.SetPrincipalPolicy((PrincipalPolicy)x);
        domain.SetPrincipalPolicy(PrincipalPolicy.NoPrincipal);
        var permissions = domain.PermissionSet;
        if (permissions == null || permissions == domain.PermissionSet) return -1;
        if (permissions.Count != 0 || permissions.IsEmpty() || permissions.IsUnrestricted()) return -2;
        if (permissions.IsReadOnly || permissions.IsSynchronized) return -3;
        return x ^ 13;
    }

    public static int CurrentThread(int x)
    {
        int id = AppDomain.GetCurrentThreadId();
        return id > 0 && id == AppDomain.GetCurrentThreadId() ? x ^ 7 : -1;
    }

    public static int MemoryAccounting(int x)
    {
        var domain = AppDomain.CurrentDomain;
        long before = domain.MonitoringTotalAllocatedMemorySize;
        // Use a large allocation. The process counter can include previously
        // reserved space, so its delta need not equal the array payload.
        var live = new int[32768];
        live[0] = x;
        GC.Collect();
        long survived = domain.MonitoringSurvivedMemorySize;
        if (survived < 131072 || survived != AppDomain.MonitoringSurvivedProcessMemorySize) return -1;
        if (domain.MonitoringTotalAllocatedMemorySize <= before) return -2;
        return live[0] ^ 31;
    }
}
