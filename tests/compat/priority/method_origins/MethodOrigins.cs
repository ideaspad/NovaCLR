extern alias West;

using System;
using System.Reflection;
using System.Runtime.Loader;
using Projects;
using Other = West::Projects;
using Map = System.Func<int, int>;

public sealed class MethodHome
{
    public MethodHome() { }
    public static T Echo<T>(T value) => value;
    public static void Apply<T>() { }
    public static void Match<T, U>() where T : class where U : T, new() { }
}

public sealed class StructHolder<T> where T : struct { }

public static class MethodOrigins
{
    private static Assembly Read(AssemblyLoadContext owner, string file)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(file)!;
        var image = owner.LoadFromStream(stream);
        stream.Close();
        return image;
    }

    public static int SameToken(int x)
    {
        MethodInfo open = typeof(MethodHome).GetMethod("Apply")!;
        MethodInfo a = open.MakeGenericMethod(typeof(int));
        MethodInfo b = open.MakeGenericMethod(typeof(string));
        MethodInfo c = new Map(new Router(x).Apply<int>).Method;
        MethodInfo d = new Map(new Other.Router(x).Apply<int>).Method;
        int flags = a != b && a != c && c != d ? 1 : 0;
        if (a.MetadataToken == c.MetadataToken && c.MetadataToken == d.MetadataToken) flags |= 2;
        if (a.MetadataToken == open.MetadataToken && a.HasSameMetadataDefinitionAs(b)) flags |= 4;
        if (a.HasSameMetadataDefinitionAs(open) && !a.HasSameMetadataDefinitionAs(c)) flags |= 8;
        if (!c.HasSameMetadataDefinitionAs(d) && a.Module != c.Module && c.Module != d.Module) flags |= 16;
        if (a.Name == "Apply" && a.DeclaringType == typeof(MethodHome) && a.ReflectedType == typeof(MethodHome))
            flags |= 32;
        return x ^ flags;
    }

    public static int ExternalThenLocal(int x)
    {
        var source = new Router(x);
        var local = typeof(MethodHome).GetMethod("Apply")!;
        var remote = typeof(Router).GetMethod("Apply")!;
        var foreign = new Map(source.Apply<string>).Method;
        var method = local.MakeGenericMethod(typeof(int));
        int flags = foreign.IsGenericMethod && !foreign.IsGenericMethodDefinition ? 1 : 0;
        if (method.IsGenericMethod && !method.IsGenericMethodDefinition) flags |= 2;
        if (foreign.GetGenericArguments()[0] == typeof(string)) flags |= 4;
        if (method.GetGenericArguments()[0] == typeof(int)) flags |= 8;
        if (foreign.HasSameMetadataDefinitionAs(remote) && remote.IsGenericMethodDefinition) flags |= 16;
        if (method.GetGenericMethodDefinition() == local && local.IsGenericMethodDefinition) flags |= 32;
        var rebound = foreign.CreateDelegate<Map>(new Router(x ^ 9));
        if (foreign == rebound.Method && foreign != method) flags |= 64;
        return rebound(x) ^ flags;
    }

    public static int PrivateThenLocal(int x)
    {
        var owner = new AssemblyLoadContext("scope", true);
        _ = Read(owner, "First.dll");
        var image = Read(owner, "Dispatch.dll");
        var stores = image.GetType("Yard.Stores")!.GetInterfaces()[0].GetGenericArguments();
        var a = stores[0];
        var b = stores[1];
        var first = a.GetMethod("Send", a.GetGenericArguments())!;
        var second = b.GetMethod("Send", b.GetGenericArguments())!;
        var open = typeof(MethodHome).GetMethod("Apply")!;
        var local = open.MakeGenericMethod(typeof(int));
        int flags = first != second && first.HasSameMetadataDefinitionAs(second) ? 1 : 0;
        if (!first.IsGenericMethod && !second.IsGenericMethodDefinition) flags |= 2;
        if (first.GetGenericArguments().Length == 0 && second.GetGenericArguments().Length == 0) flags |= 4;
        owner.Unload();
        GC.Collect();
        if (first.Module == image.ManifestModule && first.DeclaringType == a) flags |= 8;
        if (first != local && !local.HasSameMetadataDefinitionAs(first)) flags |= 16;
        if (open.MakeGenericMethod(typeof(int)) == local && local.GetGenericArguments()[0] == typeof(int))
            flags |= 32;
        return x ^ flags;
    }

    public static int ArgumentsAfterFailure(int x)
    {
        var open = typeof(MethodHome).GetMethod("Match")!;
        var local = open.MakeGenericMethod(typeof(object), typeof(MethodHome));
        var foreign = new Map(new Router(x).Apply<string>).Method;
        int flags = 0;
        try { open.MakeGenericMethod(typeof(int)); }
        catch (ArgumentException e) { if (e.ParamName == null && e.HResult == -2147024809) flags |= 1; }
        if (local == open.MakeGenericMethod(typeof(object), typeof(MethodHome))) flags |= 2;
        if (local.GetGenericMethodDefinition() == open) flags |= 4;
        if (foreign.GetGenericArguments()[0] == typeof(string)) flags |= 8;
        if (local.GetGenericArguments()[1] == typeof(MethodHome)) flags |= 16;
        return x ^ flags;
    }

    public static int ValidationRecovery(int x)
    {
        var open = typeof(MethodHome).GetMethod("Apply")!;
        var a = open.MakeGenericMethod(typeof(int));
        var b = new Map(new Router(x).Apply<string>).Method;
        int flags = 0;
        try { typeof(StructHolder<>).MakeGenericType(typeof(string)); }
        catch (ArgumentException e)
        {
            if (e.Message == "GenericArguments[0], 'System.String', on 'StructHolder`1[T]' violates the constraint of type 'T'.")
                flags |= 1;
            if (e.InnerException is TypeLoadException cause &&
                cause.Message == "GenericArguments[0], 'System.String', on 'StructHolder`1[T]' violates the constraint of type parameter 'T'.")
                flags |= 2;
        }
        if (a == open.MakeGenericMethod(typeof(int)) && b.GetGenericArguments()[0] == typeof(string)) flags |= 4;
        if (a.IsConstructedGenericMethod && b.IsConstructedGenericMethod && !open.IsConstructedGenericMethod) flags |= 8;
        if (a.GetGenericMethodDefinition() == open && !a.HasSameMetadataDefinitionAs(b)) flags |= 16;
        return flags ^ x;
    }

    public static void Main()
    {
        Func<int, int>[] entries = { SameToken, ExternalThenLocal, PrivateThenLocal, ArgumentsAfterFailure, ValidationRecovery };
        foreach (var entry in entries)
        {
            Console.Write("MethodOrigins\t" + entry.Method.Name);
            foreach (int input in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + entry(input));
            Console.WriteLine();
        }
    }
}
