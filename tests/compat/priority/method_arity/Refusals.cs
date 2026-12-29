using System;
using System.Reflection;
using System.Runtime.Loader;

public static class Refusals
{
    private const BindingFlags Exact = BindingFlags.Public | BindingFlags.Static | BindingFlags.ExactBinding;

    private static Assembly Open(AssemblyLoadContext owner)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("Choices.dll")!;
        var assembly = owner.LoadFromStream(stream);
        stream.Close();
        return assembly;
    }

    private static Type Form(Assembly image) =>
        image.GetType("Catalog.Forms")!.GetInterfaces()[0].GetGenericArguments()[0];

    public static int NonNullBinder(int x)
    {
        var owner = new AssemblyLoadContext("refuse", true);
        var t = Form(Open(owner));
        var m = t.GetMethod("Read", 1, Exact, Type.DefaultBinder, t.GetGenericArguments(), null);
        owner.Unload();
        return x ^ (m != null ? 1 : 0);
    }

    public static int NonNullModifiers(int x)
    {
        var owner = new AssemblyLoadContext("refuse", true);
        var t = Form(Open(owner));
        var m = t.GetMethod("Read", 1, t.GetGenericArguments(), new ParameterModifier[1]);
        owner.Unload();
        return x ^ (m != null ? 1 : 0);
    }

    public static int OpenOwner(int x)
    {
        var owner = new AssemblyLoadContext("refuse", true);
        var t = Open(owner).GetType("Catalog.Route`2")!;
        var m = t.GetMethod("Read", 1, new[] { typeof(int) });
        owner.Unload();
        return x ^ (m == null ? 1 : 0);
    }

    public static int UnplannedOwner(int x)
    {
        Type t = x == 0 ? typeof(string) : typeof(int);
        var m = t.GetMethod("Missing", 1, new Type[0]);
        return x ^ (m == null ? 1 : 0);
    }

    public static int DirectCallSite(int x)
    {
        var m = typeof(string).GetMethod("Missing", 1, new Type[0]);
        return x ^ (m == null ? 1 : 0);
    }

    public static int UnsupportedOverload(int x)
    {
        var owner = new AssemblyLoadContext("refuse", true);
        var t = Form(Open(owner));
        var m = t.GetMethod("Read", t.GetGenericArguments(), null);
        owner.Unload();
        return x ^ (m != null ? 1 : 0);
    }

    public static int Recovery(int x)
    {
        var owner = new AssemblyLoadContext("refuse", true);
        var t = Form(Open(owner));
        var a = new[] { t.GetGenericArguments()[0] };
        int flags = t.GetMethod("Read", 0, Exact, a) != null ? 1 : 0;
        if (t.GetMethod("Read", 1, Exact, a) != null) flags |= 2;
        if (t.GetMethod("Read", 2, Exact, a) != null) flags |= 4;
        if (t.GetMethod("Read", 3, Exact, a) == null) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }
}
