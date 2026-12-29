using System;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Resources;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

namespace Store.Labels
{
    public class Group { public class Item { } }
}

public static class PrivateResources
{
    private const string Label = "Store.Labels.Group+Item";
    private const string Second = "Store.Other.Box+Nested+Item";
    private const string Absent = "Store.Absent.Group+Item";
    private const string Base = "Store.Labels.Item";

    private static Assembly Load(AssemblyLoadContext owner, string name)
    {
        using var input = Assembly.GetExecutingAssembly().GetManifestResourceStream(name);
        return owner.LoadFromStream(input);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Assembly Detached(string name)
    {
        var owner = new AssemblyLoadContext("assets", true);
        try { return Load(owner, name); }
        finally { owner.Unload(); }
    }

    public static int Explicit(int x)
    {
        var owner = Detached("A.dll");
        var type = owner.GetType(Label);
        var manager = new ResourceManager(Base, owner);
        int flags = type.Namespace == "Store.Labels" && type.Name == "Item" ? 1 : 0;
        if (type.Assembly == owner && type.IsCollectible) flags |= 2;
        if (manager.GetString("Origin", CultureInfo.InvariantCulture) == "first") flags |= 4;
        return flags ^ x;
    }

    public static int Dynamic(int x)
    {
        var owner = Detached("A.dll");
        var type = owner.GetType(Label);
        var manager = new ResourceManager(type);
        int flags = manager.BaseName == Base ? 1 : 0;
        if (manager.GetString("Origin", CultureInfo.InvariantCulture) == "first") flags |= 2;
        var local = new ResourceManager(typeof(Store.Labels.Group.Item));
        if (local.GetString("Origin", CultureInfo.InvariantCulture) == "caller") flags |= 4;
        if (type != typeof(Store.Labels.Group.Item) && type.Assembly != Assembly.GetExecutingAssembly()) flags |= 8;
        manager.ReleaseAllResources();
        if (manager.GetString("Origin", CultureInfo.InvariantCulture) == "first") flags |= 16;
        return flags ^ x;
    }

    public static int Nested(int x)
    {
        var source = Detached("B.dll");
        var type = source.GetType(Second);
        var manager = new ResourceManager(type);
        var global = new ResourceManager(source.GetType("Group+Item"));
        int flags = manager.BaseName == "Store.Other.Item" && global.BaseName == "Item" ? 1 : 0;
        if (manager.GetString("Origin", CultureInfo.InvariantCulture) == "second-other") flags |= 2;
        if (global.GetString("Origin", CultureInfo.InvariantCulture) == "second-global") flags |= 4;
        if (type.FullName == Second && type.Namespace == "Store.Other") flags |= 8;
        if (manager.GetString("Missing", CultureInfo.InvariantCulture) == null) flags |= 16;
        return flags ^ x;
    }

    public static int Distinct(int x)
    {
        var left = Detached("A.dll");
        var right = Detached("B.dll");
        var a = left.GetType(Label);
        var b = right.GetType(Label);
        var first = new ResourceManager(a);
        var second = new ResourceManager(b);
        int flags = a != b && left != right && left.FullName == right.FullName ? 1 : 0;
        if (first.BaseName == second.BaseName && a.FullName == b.FullName) flags |= 2;
        if (first.GetString("Origin", CultureInfo.InvariantCulture) == "first") flags |= 4;
        if (second.GetString("Origin", CultureInfo.InvariantCulture) == "second") flags |= 8;
        first.ReleaseAllResources();
        GC.Collect();
        if (second.GetString("Origin", CultureInfo.InvariantCulture) == "second") flags |= 16;
        if (first.GetString("Origin", CultureInfo.InvariantCulture) == "first") flags |= 32;
        return flags ^ x;
    }

    public static int Culture(int x)
    {
        var owner = new AssemblyLoadContext("languages", true);
        try
        {
            var de = Load(owner, "De.dll");
            var fr = Load(owner, "Fr.dll");
            var one = owner.LoadFromAssemblyName(new AssemblyName("Parcel.resources, Culture=FR"));
            var two = owner.LoadFromAssemblyName(new AssemblyName("Parcel.resources, Culture=de"));
            int flags = one == fr && two == de ? 1 : 0;
            var first = new ResourceManager(one.GetType(Label));
            var second = new ResourceManager(two.GetType(Label));
            if (first.GetString("Origin", CultureInfo.InvariantCulture) == "french") flags |= 2;
            if (second.GetString("Origin", CultureInfo.InvariantCulture) == "german") flags |= 4;
            if (first.BaseName == Base && second.BaseName == Base) flags |= 8;
            return flags ^ x;
        }
        finally { owner.Unload(); }
    }

    public static int OwnerLifetime(int x)
    {
        var manager = new ResourceManager(Detached("B.dll").GetType(Label));
        GC.Collect();
        GC.WaitForPendingFinalizers();
        GC.Collect();
        int flags = manager.GetString("Origin", CultureInfo.InvariantCulture) == "second" ? 1 : 0;
        var set = manager.GetResourceSet(CultureInfo.InvariantCulture, true, true);
        if (set.GetString("Origin") == "second") flags |= 2;
        manager.ReleaseAllResources();
        GC.Collect();
        if (manager.GetString("Origin", CultureInfo.InvariantCulture) == "second") flags |= 4;
        return flags ^ x;
    }

    public static int Missing(int x)
    {
        var owner = Detached("A.dll");
        var missing = new ResourceManager(owner.GetType(Absent));
        int flags = missing.BaseName == "Store.Absent.Item" ? 1 : 0;
        try { missing.GetString("Origin", CultureInfo.InvariantCulture); }
        catch (MissingManifestResourceException) { flags |= 2; }
        try { new ResourceManager(owner.GetType("Store.Unknown")); }
        catch (ArgumentNullException ex) { if (ex.ParamName == "resourceSource") flags |= 4; }
        if (new ResourceManager(owner.GetType(Label)).GetString("Origin", CultureInfo.InvariantCulture) == "first")
            flags |= 8;
        return flags ^ x;
    }

    private static int seen;

    private static Assembly Fallback(object sender, ResolveEventArgs args)
    {
        if (args.Name == "Store.Absent.Item.resources") seen |= 1;
        if (args.RequestingAssembly.GetName().Name == "Parcel.resources") seen |= 2;
        if (args.RequestingAssembly.IsCollectible) seen |= 4;
        return Assembly.GetExecutingAssembly();
    }

    public static int Resolver(int x)
    {
        var manager = new ResourceManager(Detached("A.dll").GetType(Absent));
        var handler = new ResolveEventHandler(Fallback);
        seen = 0;
        AppDomain.CurrentDomain.ResourceResolve += handler;
        try
        {
            if (manager.GetString("Origin", CultureInfo.InvariantCulture) == "fallback") seen |= 8;
        }
        finally { AppDomain.CurrentDomain.ResourceResolve -= handler; }
        if (manager.GetString("Origin", CultureInfo.InvariantCulture) == "fallback") seen |= 16;
        manager.ReleaseAllResources();
        try { manager.GetString("Origin", CultureInfo.InvariantCulture); }
        catch (MissingManifestResourceException) { seen |= 32; }
        return seen ^ x;
    }

    private static void Write(string name, Func<int, int> call)
    {
        Console.Write("PrivateResources\t" + name);
        foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + call(x));
        Console.WriteLine();
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Write(nameof(Explicit), Explicit);
        Write(nameof(Dynamic), Dynamic);
        Write(nameof(Nested), Nested);
        Write(nameof(Distinct), Distinct);
        Write(nameof(Culture), Culture);
        Write(nameof(OwnerLifetime), OwnerLifetime);
        Write(nameof(Missing), Missing);
        Write(nameof(Resolver), Resolver);
    }
}
