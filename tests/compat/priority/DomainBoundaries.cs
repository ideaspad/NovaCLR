#nullable disable
using System;
using System.Linq;
using System.Reflection;
using System.Runtime.Loader;

public static class DomainSnapshotCases
{
    public static int Assemblies(int x)
    {
        var domain = AppDomain.CurrentDomain;
        var current = Assembly.GetExecutingAssembly();
        var items = domain.GetAssemblies();
        if (items == domain.GetAssemblies()) return -1;
        int found = 0;
        for (int i = 0; i < items.Length; ++i)
            if (items[i] == current) ++found;
        var reflection = domain.ReflectionOnlyGetAssemblies();
        if (reflection.Length != 0 || reflection != domain.ReflectionOnlyGetAssemblies()) return -2;
        try { return reflection[0] == current ? -3 : -4; }
        catch (IndexOutOfRangeException) { return x ^ found; }
    }

    public static int ContextMembers(int x)
    {
        var current = Assembly.GetExecutingAssembly();
        var query = AssemblyLoadContext.Default.Assemblies;
        if (!query.Any() || !query.Contains(current)) return -1;
        var items = query.ToArray();
        int count = 0;
        for (int i = 0; i < items.Length; ++i)
            if (items[i] == current) ++count;
        var empty = new AssemblyLoadContext(null, true);
        if (empty.Assemblies.Any() || empty.Assemblies.Count() != 0 || empty.Assemblies.ToArray().Length != 0)
            return -2;
        empty.Unload();
        return x ^ count;
    }

    private static int observed;

    private static void CheckVisible(AssemblyLoadContext context)
    {
        observed = AssemblyLoadContext.All.Contains(context) ? 8 : 0;
    }

    public static int Delayed(int x)
    {
        var live = AssemblyLoadContext.All;
        var context = new AssemblyLoadContext("snapshots", true);
        if (!live.Contains(context)) return -1;
        var snapshot = live.ToArray();
        int before = live.Count();
        observed = 0;
        context.Unloading += new Action<AssemblyLoadContext>(CheckVisible);
        context.Unload();
        if (live.Contains(context) || live.Count() != before - 1) return -2;
        int found = 0;
        for (int i = 0; i < snapshot.Length; ++i)
            if (snapshot[i] == context) ++found;
        return x ^ observed ^ found;
    }

    public static int DirectoryOverride(int x)
    {
        var domain = AppDomain.CurrentDomain;
        var setup = domain.SetupInformation;
        domain.SetData("APP_CONTEXT_BASE_DIRECTORY", "vfs://first/");
        if (domain.BaseDirectory == "vfs://first/" && setup.ApplicationBase == "vfs://first/") x ^= 1;
        domain.SetData("APP_CONTEXT_BASE_DIRECTORY", "vfs://next");
        if (domain.BaseDirectory == "vfs://next" && setup.ApplicationBase == "vfs://next") x ^= 2;
        domain.SetData("APP_CONTEXT_BASE_DIRECTORY", null);
        return x;
    }

    public static int Description(int x)
    {
        var domain = AppDomain.CurrentDomain;
        string description = domain.ToString();
        if (!description.StartsWith("Name:" + domain.FriendlyName, StringComparison.Ordinal) ||
            !description.EndsWith("There are no context policies.", StringComparison.Ordinal)) return -1;
        if (AssemblyLoadContext.Default.ToString() != "\"Default\" System.Runtime.Loader.DefaultAssemblyLoadContext #0")
            return -2;
        var a = new AssemblyLoadContext("alpha", true);
        var b = new AssemblyLoadContext("alpha", true);
        string previous = a.ToString();
        if (previous == b.ToString() ||
            !previous.StartsWith("\"alpha\" System.Runtime.Loader.AssemblyLoadContext #", StringComparison.Ordinal))
            return -3;
        a.Unload();
        b.Unload();
        return previous == a.ToString() ? x ^ 17 : -4;
    }
}
