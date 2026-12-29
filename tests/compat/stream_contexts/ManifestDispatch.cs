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

namespace 資料.標籤
{
    public class Box { public class Entry { } }
}

public static class ManifestDispatch
{
    private const string Label = "Store.Labels.Group+Item";
    private const string Nested = "Store.Other.Box+Nested+Item";
    private const string Tail = "Item.resources";

    private static Assembly Load(AssemblyLoadContext context, string name)
    {
        using var input = Assembly.GetExecutingAssembly().GetManifestResourceStream(name);
        return context.LoadFromStream(input);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Assembly Detached(string name)
    {
        var owner = new AssemblyLoadContext("labels", true);
        try { return Load(owner, name); }
        finally { owner.Unload(); }
    }

    private static string Read(Stream input)
    {
        using var set = new ResourceSet(input);
        return set.GetString("Origin");
    }

    public static int Local(int x)
    {
        var owner = Assembly.GetExecutingAssembly();
        var type = typeof(Store.Labels.Group.Item);
        using var first = owner.GetManifestResourceStream(type, Tail);
        using var second = owner.GetManifestResourceStream(type, Tail);
        int flags = first != second && first.Position == 0 && second.Position == 0 ? 1 : 0;
        if (Read(first) == "caller" && second.Position == 0) flags |= 2;
        if (Read(second) == "caller") flags |= 4;
        if (owner.GetManifestResourceStream(type, "item.resources") == null) flags |= 8;
        if (owner.GetManifestResourceStream(type, "Store.Labels.Item.resources") == null) flags |= 16;
        return flags ^ x;
    }

    public static int Cross(int x)
    {
        var first = Detached("A.dll");
        var second = Detached("B.dll");
        var foreign = first.GetType(Label);
        var same = second.GetType(Label);
        var local = typeof(Store.Labels.Group.Item);
        int flags = first.FullName == second.FullName && foreign != same ? 1 : 0;
        if (Read(second.GetManifestResourceStream(foreign, Tail)) == "second") flags |= 2;
        if (Read(first.GetManifestResourceStream(same, Tail)) == "first") flags |= 4;
        if (Read(Assembly.GetExecutingAssembly().GetManifestResourceStream(foreign, Tail)) == "caller") flags |= 8;
        if (Read(first.GetManifestResourceStream(local, Tail)) == "first") flags |= 16;
        var manager = new ResourceManager(foreign);
        if (manager.GetString("Origin", CultureInfo.InvariantCulture) == "first") flags |= 32;
        return flags ^ x;
    }

    public static int Global(int x)
    {
        var owner = Detached("B.dll");
        var global = owner.GetType("Group+Item");
        int flags = global.Namespace == null ? 1 : 0;
        if (Read(owner.GetManifestResourceStream(global, Tail)) == "second-global") flags |= 2;
        if (Read(owner.GetManifestResourceStream(null, Tail)) == "second-global") flags |= 4;
        if (Read(owner.GetManifestResourceStream(owner.GetType(Nested), Tail)) == "second-other") flags |= 8;
        try { owner.GetManifestResourceStream(global, null); }
        catch (ArgumentException ex) { if (ex.ParamName == null) flags |= 16; }
        return flags ^ x;
    }

    public static int Nulls(int x)
    {
        var owner = Assembly.GetExecutingAssembly();
        int flags = 0;
        try { owner.GetManifestResourceStream(null, null); }
        catch (ArgumentNullException ex) { if (ex.ParamName == "type") flags |= 1; }
        try { owner.GetManifestResourceStream(null, ""); }
        catch (ArgumentException ex) { if (ex.ParamName == null) flags |= 2; }
        if (Read(owner.GetManifestResourceStream(null, "Store.Labels.Item.resources")) == "caller") flags |= 4;
        if (Read(owner.GetManifestResourceStream(typeof(Store.Labels.Group.Item), Tail + "\0suffix")) == "caller")
            flags |= 8;
        return flags ^ x;
    }

    public static int Culture(int x)
    {
        var context = new AssemblyLoadContext("cultures", true);
        try
        {
            var fr = Load(context, "Fr.dll");
            var de = Load(context, "De.dll");
            var source = context.LoadFromAssemblyName(new AssemblyName("Parcel.resources, Culture=FR"));
            var type = de.GetType(Label);
            int flags = source == fr && type.Assembly == de ? 1 : 0;
            if (Read(source.GetManifestResourceStream(type, Tail)) == "french") flags |= 2;
            if (Read(de.GetManifestResourceStream(fr.GetType(Label), Tail)) == "german") flags |= 4;
            if (Read(source.GetManifestResourceStream(de.GetType(Nested), Tail)) == "french-other") flags |= 8;
            return flags ^ x;
        }
        finally { context.Unload(); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Stream Borrow()
    {
        return Detached("B.dll").GetManifestResourceStream(Detached("A.dll").GetType(Nested), Tail);
    }

    public static int Lifetime(int x)
    {
        using var input = Borrow();
        GC.Collect();
        GC.WaitForPendingFinalizers();
        GC.Collect();
        int flags = input.CanRead && !input.CanWrite && input.Length > 0 ? 1 : 0;
        if (Read(input) == "second-other") flags |= 2;
        var manager = new ResourceManager(Detached("A.dll").GetType(Nested));
        GC.Collect();
        if (manager.GetString("Origin", CultureInfo.InvariantCulture) == "first-other") flags |= 4;
        manager.ReleaseAllResources();
        if (manager.GetString("Origin", CultureInfo.InvariantCulture) == "first-other") flags |= 8;
        return flags ^ x;
    }

    private static int seen;

    private static Assembly Fallback(object sender, ResolveEventArgs args)
    {
        GC.Collect();
        if (args.RequestingAssembly.IsCollectible) seen |= 1;
        if (args.RequestingAssembly.GetName().Name == "Parcel.resources") seen |= 2;
        if (args.Name == "Store.Absent.Item.resources")
        {
            seen |= 4;
            return Assembly.GetExecutingAssembly();
        }
        if (args.Name == "Store.Labels") seen |= 8;
        if (args.Name == "Store.Labels.") seen |= 16;
        if (args.Name == "System.IO.NotFound") seen |= 32;
        return null;
    }

    public static int Resolver(int x)
    {
        var handler = new ResolveEventHandler(Fallback);
        seen = 0;
        AppDomain.CurrentDomain.ResourceResolve += handler;
        try
        {
            var missing = Detached("B.dll").GetType("Store.Absent.Group+Item");
            if (Read(Detached("A.dll").GetManifestResourceStream(missing, Tail)) == "fallback") seen |= 64;
            var local = typeof(Store.Labels.Group.Item);
            Detached("A.dll").GetManifestResourceStream(local, null);
            Detached("B.dll").GetManifestResourceStream(local, "");
            Detached("A.dll").GetManifestResourceStream(typeof(Stream), "NotFound");
        }
        finally { AppDomain.CurrentDomain.ResourceResolve -= handler; }
        return seen ^ x;
    }

    public static int Direct(int x)
    {
        var owner = Detached("B.dll");
        int flags = 0;
        try { owner.GetManifestResourceStream(null); }
        catch (ArgumentNullException ex) { if (ex.ParamName == null) flags |= 1; }
        try { owner.GetManifestResourceStream(""); }
        catch (ArgumentException ex) { if (ex.ParamName == null) flags |= 2; }
        if (owner.GetManifestResourceStream("missing") == null) flags |= 4;
        var input = owner.GetManifestResourceStream("Store.Labels.Item.resources\0ignored");
        GC.Collect();
        if (Read(input) == "second") flags |= 8;
        return flags ^ x;
    }

    public static int Namespaces(int x)
    {
        var owner = Assembly.GetExecutingAssembly();
        var local = typeof(資料.標籤.Box.Entry);
        var other = Detached("A.dll").GetType(Nested);
        int flags = local.Namespace == "資料.標籤" ? 1 : 0;
        if (owner.GetManifestResourceStream(local, Tail) == null) flags |= 2;
        if (typeof(string).Namespace == "System") flags |= 4;
        if (typeof(Stream).Namespace == "System.IO") flags |= 8;
        GC.Collect();
        if (other.Namespace == "Store.Other") flags |= 16;
        if (typeof(ManifestDispatch).Namespace == null) flags |= 32;
        return flags ^ x;
    }

    private static void Write(string name, Func<int, int> call)
    {
        Console.Write("ManifestDispatch\t" + name);
        foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + call(x));
        Console.WriteLine();
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Write(nameof(Local), Local);
        Write(nameof(Cross), Cross);
        Write(nameof(Global), Global);
        Write(nameof(Nulls), Nulls);
        Write(nameof(Culture), Culture);
        Write(nameof(Lifetime), Lifetime);
        Write(nameof(Resolver), Resolver);
        Write(nameof(Direct), Direct);
        Write(nameof(Namespaces), Namespaces);
    }
}
