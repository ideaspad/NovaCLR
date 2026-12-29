#nullable disable
#pragma warning disable CS0618, SYSLIB0018
using System;
using System.IO;
using System.Reflection;
using System.Runtime.ExceptionServices;
using System.Runtime.Loader;

public static class AssemblyEventCases
{
    private static int generation;
    private static int trace;

    private static Assembly Decline(object sender, ResolveEventArgs args)
    {
        if (sender == null || args.RequestingAssembly != Assembly.GetExecutingAssembly()) trace = -100;
        if (!args.Name.Contains("Culture=neutral, PublicKeyToken=null", StringComparison.Ordinal)) trace = -200;
        trace = 10 * trace + 1;
        return null;
    }

    private static Assembly Accept(object sender, ResolveEventArgs args)
    {
        trace = 10 * trace + 2;
        return Assembly.GetExecutingAssembly();
    }

    private static Assembly Fail(object sender, ResolveEventArgs args)
    {
        trace = 10 * trace + 3;
        throw new InvalidOperationException();
    }

    private static string Missing() => "NovaClrMissing" + new string('Z', ++generation);

    public static int Resolve(int x)
    {
        var domain = AppDomain.CurrentDomain;
        var first = new ResolveEventHandler(Decline);
        var second = new ResolveEventHandler(Accept);
        var last = new ResolveEventHandler(Fail);
        string name = Missing();
        trace = 0;
        domain.AssemblyResolve += first;
        domain.AssemblyResolve += first;
        domain.AssemblyResolve += second;
        domain.AssemblyResolve -= first;
        domain.AssemblyResolve += last;
        var assembly = Assembly.Load(name);
        domain.AssemblyResolve -= last;
        domain.AssemblyResolve -= first;
        domain.AssemblyResolve -= second;
        if (assembly != Assembly.GetExecutingAssembly() || Assembly.Load(name) != assembly) return -1;
        return trace ^ x;
    }

    public static int MissingAssembly(int x)
    {
        var domain = AppDomain.CurrentDomain;
        var handler = new ResolveEventHandler(Decline);
        trace = 0;
        domain.AssemblyResolve += handler;
        try { Assembly.Load(Missing()); }
        catch (FileNotFoundException) { x ^= 4; }
        domain.AssemblyResolve -= handler;
        try { Assembly.Load(Missing()); }
        catch (FileNotFoundException) { x ^= 8; }
        return trace ^ x;
    }

    public static int HandlerException(int x)
    {
        var domain = AppDomain.CurrentDomain;
        var handler = new ResolveEventHandler(Fail);
        trace = 0;
        domain.AssemblyResolve += handler;
        try { Assembly.Load(Missing()); }
        catch (FileLoadException error)
        {
            if (error.InnerException is InvalidOperationException) x ^= 8;
        }
        domain.AssemblyResolve -= handler;
        return trace ^ x;
    }

    private static void UnloadOne(AssemblyLoadContext context)
    {
        trace = trace * 10 + (context.Name == "events" ? 1 : 9);
    }

    private static void UnloadTwo(AssemblyLoadContext context)
    {
        trace = trace * 10 + (context.IsCollectible ? 2 : 8);
    }

    public static int Unloading(int x)
    {
        var context = new AssemblyLoadContext("events", true);
        var first = new Action<AssemblyLoadContext>(UnloadOne);
        var second = new Action<AssemblyLoadContext>(UnloadTwo);
        trace = 0;
        context.Unloading += first;
        context.Unloading += second;
        context.Unloading += first;
        context.Unloading -= first;
        context.Unload();
        context.Unload();
        context.Unloading += second;
        context.Unload();
        return trace ^ x;
    }

    private static void Terminating(object sender, UnhandledExceptionEventArgs args) => trace += 1;
    private static void FirstChance(object sender, FirstChanceExceptionEventArgs args)
    {
        trace = trace * 10 + (sender == null ? 1 : 2) + (args.Exception is InvalidOperationException ? 4 : 8);
    }

    public static int BeforeCatch(int x)
    {
        var domain = AppDomain.CurrentDomain;
        var notify = new EventHandler<FirstChanceExceptionEventArgs>(FirstChance);
        trace = 0;
        domain.FirstChanceException += notify;
        try { throw new InvalidOperationException(); }
        catch (InvalidOperationException) { trace = trace * 10 + 2; }
        domain.FirstChanceException -= notify;
        try { throw new InvalidOperationException(); }
        catch (InvalidOperationException) { trace = trace * 10 + 3; }
        return x ^ trace;
    }
    private static void ProcessEvent(object sender, EventArgs args) => trace += 2;
    private static void Loaded(object sender, AssemblyLoadEventArgs args) => trace += 4;

    public static int Subscriptions(int x)
    {
        var domain = AppDomain.CurrentDomain;
        var terminating = new UnhandledExceptionEventHandler(Terminating);
        var other = new EventHandler(ProcessEvent);
        var resolver = new ResolveEventHandler(Decline);
        var loaded = new AssemblyLoadEventHandler(Loaded);
        trace = 0;
        domain.UnhandledException += terminating;
        domain.DomainUnload += other;
        domain.ProcessExit += other;
        domain.TypeResolve += resolver;
        domain.ResourceResolve += resolver;
        domain.ReflectionOnlyAssemblyResolve += resolver;
        domain.AssemblyLoad += loaded;
        try { throw new InvalidOperationException(); }
        catch (InvalidOperationException) { x ^= 31; }
        domain.AssemblyLoad -= loaded;
        domain.ReflectionOnlyAssemblyResolve -= resolver;
        domain.ResourceResolve -= resolver;
        domain.TypeResolve -= resolver;
        domain.ProcessExit -= other;
        domain.DomainUnload -= other;
        domain.UnhandledException -= terminating;
        return x ^ trace;
    }
}
