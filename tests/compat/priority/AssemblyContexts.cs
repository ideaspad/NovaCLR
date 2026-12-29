#nullable disable
using System;
using System.Reflection;
using System.Runtime.Loader;

public static class AssemblyContextCases
{
    public static int Contexts(int x)
    {
        var standard = AssemblyLoadContext.Default;
        if (standard.Name != "Default" || standard.IsCollectible) return -1;
        var a = new AssemblyLoadContext("same", true);
        var b = new AssemblyLoadContext("same", true);
        var c = new AssemblyLoadContext(null, true);
        if (a == b || a == standard || c.Name != null) return -2;
        if (!a.IsCollectible || a.Name != "same" || b.Name != a.Name) return -3;
        a.Unload();
        b.Unload();
        c.Unload();
        a.Unload();
        return a.IsCollectible && a.Name == "same" ? x ^ 31 : -4;
    }

    public static int Unload(int x)
    {
        try { AssemblyLoadContext.Default.Unload(); }
        catch (InvalidOperationException) { x ^= 1; }
        var fixedContext = new AssemblyLoadContext("fixed", false);
        try { fixedContext.Unload(); }
        catch (InvalidOperationException) { x ^= 2; }
        try { AssemblyLoadContext.GetLoadContext(null); }
        catch (ArgumentNullException) { x ^= 4; }
        return x;
    }

    public static int Scope(int x)
    {
        var a = new AssemblyLoadContext("one", true);
        var b = new AssemblyLoadContext("two", true);
        var saved = AssemblyLoadContext.CurrentContextualReflectionContext;
        var outer = a.EnterContextualReflection();
        if (AssemblyLoadContext.CurrentContextualReflectionContext == a) x ^= 1;
        var inner = b.EnterContextualReflection();
        if (AssemblyLoadContext.CurrentContextualReflectionContext == b) x ^= 2;
        var copy = inner;
        inner.Dispose();
        if (AssemblyLoadContext.CurrentContextualReflectionContext == a) x ^= 4;
        copy.Dispose();
        outer.Dispose();
        if (AssemblyLoadContext.CurrentContextualReflectionContext == saved) x ^= 8;
        a.Unload();
        b.Unload();
        return x;
    }

    public static int AssemblyScope(int x)
    {
        var assembly = Assembly.GetExecutingAssembly();
        var saved = AssemblyLoadContext.CurrentContextualReflectionContext;
        var outer = AssemblyLoadContext.EnterContextualReflection(assembly);
        if (AssemblyLoadContext.CurrentContextualReflectionContext == AssemblyLoadContext.Default) x ^= 1;
        var reset = AssemblyLoadContext.EnterContextualReflection(null);
        if (AssemblyLoadContext.CurrentContextualReflectionContext == null) x ^= 2;
        reset.Dispose();
        if (AssemblyLoadContext.CurrentContextualReflectionContext == AssemblyLoadContext.Default) x ^= 4;
        outer.Dispose();
        if (AssemblyLoadContext.CurrentContextualReflectionContext == saved) x ^= 8;
        return x;
    }

    public static int KnownAssembly(int x)
    {
        var assembly = Assembly.GetExecutingAssembly();
        if (assembly.IsCollectible || assembly.IsDynamic) return -1;
        if (AssemblyLoadContext.GetLoadContext(assembly) != AssemblyLoadContext.Default) return -2;
        string name = assembly.FullName;
        if (name.Length == 0 || Assembly.Load(name) != assembly) return -3;
        if (AppDomain.CurrentDomain.Load(name) != assembly) return -4;
        return x ^ 23;
    }

    public static int Events(int x)
    {
        var assembly = Assembly.GetExecutingAssembly();
        var first = new ResolveEventArgs(null);
        var next = new ResolveEventArgs("child", assembly);
        var loaded = new AssemblyLoadEventArgs(assembly);
        if (first.Name != null || first.RequestingAssembly != null) return -1;
        if (next.Name != "child" || next.RequestingAssembly != assembly) return -2;
        if (loaded.LoadedAssembly != assembly) return -3;
        return new AssemblyLoadEventArgs(null).LoadedAssembly == null ? x ^ 7 : -4;
    }

    public static int BadImages(int x)
    {
        byte[] data = new byte[2];
        data[0] = 77;
        data[1] = 90;
        try { Assembly.Load(data); }
        catch (BadImageFormatException) { x ^= 1; }
        try { Assembly.Load(new byte[0], null); }
        catch (BadImageFormatException) { x ^= 2; }
        try { AppDomain.CurrentDomain.Load((byte[])null); }
        catch (ArgumentNullException) { x ^= 4; }
        try { AppDomain.CurrentDomain.Load(data, null); }
        catch (BadImageFormatException) { x ^= 8; }
        return x;
    }

    public static int BadNames(int x)
    {
        try { Assembly.Load((string)null); }
        catch (ArgumentNullException) { x ^= 1; }
        try { Assembly.Load(""); }
        catch (ArgumentException) { x ^= 2; }
        try { AppDomain.CurrentDomain.Load((string)null); }
        catch (ArgumentNullException) { x ^= 4; }
        try { AppDomain.CurrentDomain.Load(""); }
        catch (ArgumentException) { x ^= 8; }
        return x;
    }
}
