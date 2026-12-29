#nullable disable
using System;
using System.IO;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

internal sealed class FinalizingLoader : AssemblyLoadContext
{
    internal static int Trace;

    internal FinalizingLoader() : base(true)
    {
        Unloading += new Action<AssemblyLoadContext>(Record);
    }

    private static void Record(AssemblyLoadContext context) => Trace = Trace * 10 + 2;
    ~FinalizingLoader() { Trace = Trace * 10 + 1; }
}

public static class LoadContextCases
{
    private static int trace;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Allocate(int unload)
    {
        var loader = new FinalizingLoader();
        if (unload != 0) loader.Unload();
    }

    public static int FinalizeLoader(int x)
    {
        FinalizingLoader.Trace = 0;
        Allocate(0);
        GC.Collect();
        GC.WaitForPendingFinalizers();
        int first = FinalizingLoader.Trace;
        FinalizingLoader.Trace = 0;
        Allocate(1);
        GC.Collect();
        GC.WaitForPendingFinalizers();
        return x ^ (10 * first + FinalizingLoader.Trace);
    }

    private static Assembly Decline(AssemblyLoadContext context, AssemblyName name)
    {
        if (context.Name != "custom" || name.Name != "NoSuchComponent" ||
            name.FullName != "NoSuchComponent, Culture=neutral, PublicKeyToken=null") trace = -1;
        trace = 10 * trace + 1;
        return null;
    }

    private static Assembly Fail(AssemblyLoadContext context, AssemblyName name)
    {
        trace = 10 * trace + 2;
        throw new InvalidOperationException();
    }

    private static Assembly DomainFallback(object sender, ResolveEventArgs args)
    {
        if (args.RequestingAssembly != null || args.Name != "NoSuchComponent, Culture=neutral, PublicKeyToken=null")
            trace = -1;
        trace = 10 * trace + 3;
        return null;
    }

    private static IntPtr NativeFallback(Assembly requesting, string name)
    {
        trace = -1;
        return IntPtr.Zero;
    }

    public static int ResolveHandlers(int x)
    {
        var context = new AssemblyLoadContext("custom", true);
        var name = new AssemblyName("NoSuchComponent");
        if (name.Name != "NoSuchComponent" || name.FullName != name.Name) return -1;
        var decline = new Func<AssemblyLoadContext, AssemblyName, Assembly>(Decline);
        var fail = new Func<AssemblyLoadContext, AssemblyName, Assembly>(Fail);
        var native = new Func<Assembly, string, IntPtr>(NativeFallback);
        var fallback = new ResolveEventHandler(DomainFallback);
        trace = 0;
        context.ResolvingUnmanagedDll += native;
        context.Resolving += decline;
        context.Resolving += decline;
        context.Resolving -= decline;
        AppDomain.CurrentDomain.AssemblyResolve += fallback;
        try { context.LoadFromAssemblyName(name); }
        catch (FileNotFoundException) { x ^= 1; }
        context.Resolving += fail;
        try { context.LoadFromAssemblyName(name); }
        catch (FileLoadException e) { if (e.InnerException is InvalidOperationException) x ^= 2; }
        context.Resolving -= fail;
        context.Resolving -= decline;
        context.ResolvingUnmanagedDll -= native;
        try { context.LoadFromAssemblyName(name); }
        catch (FileNotFoundException) { x ^= 4; }
        AppDomain.CurrentDomain.AssemblyResolve -= fallback;
        context.Unload();
        return x ^ trace;
    }

    public static int ProfileHints(int x)
    {
        var context = new AssemblyLoadContext("profile", true);
        context.SetProfileOptimizationRoot(null);
        context.StartProfileOptimization(null);
        context.SetProfileOptimizationRoot("");
        context.StartProfileOptimization("");
        if (context.Name != "profile" || !context.IsCollectible) return -1;
        context.Unload();
        context.SetProfileOptimizationRoot(null);
        context.StartProfileOptimization(null);
        return x ^ 5;
    }

    public static int NameArguments(int x)
    {
        int flags = 0;
        try { _ = new AssemblyName(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "assemblyName") flags |= 1; }
        try { _ = new AssemblyName(""); }
        catch (ArgumentException e) { if (e.ParamName == "assemblyName") flags |= 2; }
        var empty = new AssemblyName();
        if (empty.Name == null && empty.FullName == "") flags |= 4;
        return x ^ flags;
    }
}
