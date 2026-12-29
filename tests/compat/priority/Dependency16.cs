#nullable disable
using System;
using System.Reflection;
using System.Runtime.Loader;

public static class DependencyCases
{
    public static int Missing(int x)
    {
        try { _ = new AssemblyDependencyResolver(x == 0 ? "nclr_missing_component_a.dll" : "nclr_missing_component_b.dll"); }
        catch (InvalidOperationException) { return x ^ 23; }
        return -1;
    }

    public static int Arguments(int x)
    {
        int flags = 0;
        try { _ = new AssemblyDependencyResolver(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "componentAssemblyPath") flags |= 1; }
        var resolver = new AssemblyDependencyResolver("");
        try { resolver.ResolveAssemblyToPath(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "assemblyName") flags |= 2; }
        try { resolver.ResolveUnmanagedDllToPath(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "unmanagedDllName") flags |= 4; }
        return x ^ flags;
    }

    public static int Lookup(int x)
    {
        var first = new AssemblyDependencyResolver("");
        var second = new AssemblyDependencyResolver("");
        if (first == second) return -1;
        var missing = new AssemblyName("nclr_missing_component");
        GC.Collect();
        if (first.ResolveAssemblyToPath(missing) != null) return -2;
        if (second.ResolveAssemblyToPath(new AssemblyName()) != null) return -3;
        if (first.ResolveUnmanagedDllToPath("nclr_nonexistent_native.dll") != null) return -4;
        if (second.ResolveUnmanagedDllToPath("") != null) return -5;
        return x ^ 0x5744;
    }
}
