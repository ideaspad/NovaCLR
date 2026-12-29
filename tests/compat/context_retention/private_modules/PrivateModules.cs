using System;
using System.IO;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

public static class PrivateModules
{
    private const string Old = "Payload, Version=1.0.0.0, Culture=neutral, PublicKeyToken=null";
    private const string New = "Payload, Version=2.1.0.0, Culture=neutral, PublicKeyToken=null";

    private static Assembly Read(AssemblyLoadContext owner, string file)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(file)!;
        var image = owner.LoadFromStream(stream);
        stream.Close();
        return image;
    }

    public static int Manifest(int x)
    {
        var owner = new AssemblyLoadContext("parcel", true);
        var image = Read(owner, "New.dll");
        var module = image.ManifestModule;
        int flags = module.Assembly == image ? 1 : 0;
        if (image.GetModule("Payload.dll") == module && image.GetModule("Missing.dll") == null) flags |= 2;
        if (module.ScopeName == "Payload.dll" && module.ModuleVersionId == image.ManifestModule.ModuleVersionId)
            flags |= 4;
        if (module.MetadataToken == 1 && module != typeof(PrivateModules).Module) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int RoundTrip(int x)
    {
        var owner = new AssemblyLoadContext("parcel", true);
        var image = Read(owner, "Old.dll");
        var type = image.GetType("Depot.Parcel", true)!;
        var module = type.Module;
        int flags = module == image.ManifestModule ? 1 : 0;
        if (module.ResolveType(type.MetadataToken) == type) flags |= 2;
        if (module.GetType("depot.parcel", true, true) == type && module.GetType("depot.parcel", true) == type &&
            module.GetType("depot.parcel") == null && module.GetType("Depot.Absent", true) == null)
            flags |= 4;
        if (module.ResolveType(type.MetadataToken, null, null) == type) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Nested(int x)
    {
        var owner = new AssemblyLoadContext("parcel", true);
        var image = Read(owner, "New.dll");
        var type = image.GetType("Depot.Parcel", true)!;
        var child = type.GetNestedType("Receipt")!;
        int flags = child == image.GetType("Depot.Parcel+Receipt") ? 1 : 0;
        if (child.DeclaringType == type && child.ReflectedType == type) flags |= 2;
        if (type.GetNestedType("Hidden") == null &&
            type.GetNestedType("HIDDEN", BindingFlags.NonPublic | BindingFlags.IgnoreCase) ==
            image.GetType("Depot.Parcel+Hidden")) flags |= 4;
        if (child.AssemblyQualifiedName == "Depot.Parcel+Receipt, " + New) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Parallel(int x)
    {
        var left = new AssemblyLoadContext("parcel", true);
        var right = new AssemblyLoadContext("parcel", true);
        var a = Read(left, "Old.dll");
        var b = Read(right, "New.dll");
        var low = Read(left, "First.dll").ManifestModule;
        var high = Read(right, "Second.dll").ManifestModule;
        var previous = AssemblyLoadContext.CurrentContextualReflectionContext;
        bool active;
        Type t;
        using (right.EnterContextualReflection())
        {
            active = AssemblyLoadContext.CurrentContextualReflectionContext == right;
            t = low.ResolveType(First.Parcel);
        }
        var u = high.ResolveType(Second.Parcel);
        int flags = active && AssemblyLoadContext.CurrentContextualReflectionContext == previous &&
                    t.Assembly == a && u.Assembly == b && t != u ? 1 : 0;
        if (t.MetadataToken == u.MetadataToken && t.Module != u.Module &&
            t.Module.ModuleVersionId != u.Module.ModuleVersionId) flags |= 2;
        if (low.ResolveType(First.Receipt) == a.GetType("Depot.Parcel+Receipt") &&
            high.ResolveType(Second.Receipt) == b.GetType("Depot.Parcel+Receipt")) flags |= 4;
        if (low.ResolveType(First.Parcel) == t && high.ResolveType(Second.Parcel) == u) flags |= 8;
        left.Unload();
        right.Unload();
        return x ^ flags;
    }

    public static int Version(int x)
    {
        var left = new AssemblyLoadContext("parcel", true);
        var right = new AssemblyLoadContext("parcel", true);
        var a = Read(left, "Old.dll");
        var b = Read(right, "New.dll");
        var high = Read(left, "Second.dll").ManifestModule;
        var low = Read(right, "First.dll").ManifestModule;
        var previous = AssemblyLoadContext.CurrentContextualReflectionContext;
        int flags = 0;
        try
        {
            using (right.EnterContextualReflection())
                _ = high.ResolveType(Second.Parcel);
        }
        catch (FileNotFoundException)
        {
            if (AssemblyLoadContext.CurrentContextualReflectionContext == previous) flags |= 1;
        }
        if (low.ResolveType(First.Parcel).Assembly == b) flags |= 2;
        if (low.ResolveType(First.Receipt) == b.GetType("Depot.Parcel+Receipt")) flags |= 4;
        if (a.ManifestModule.GetType("Depot.Parcel")!.Assembly.FullName == Old) flags |= 8;
        left.Unload();
        right.Unload();
        return x ^ flags;
    }

    public static int Retry(int x)
    {
        var owner = new AssemblyLoadContext("parcel", true);
        var sibling = new AssemblyLoadContext("parcel", true);
        var other = Read(sibling, "New.dll");
        var caller = Read(owner, "Second.dll").ManifestModule;
        int flags = 0;
        try { _ = caller.ResolveType(Second.Receipt); }
        catch (FileNotFoundException) { flags |= 1; }
        var image = Read(owner, "New.dll");
        var type = caller.ResolveType(Second.Receipt);
        if (type.Assembly == image && type != other.GetType("Depot.Parcel+Receipt")) flags |= 2;
        if (caller.ResolveType(Second.Parcel) == type.DeclaringType) flags |= 4;
        if (caller.ResolveType(Second.Receipt) == type) flags |= 8;
        owner.Unload();
        sibling.Unload();
        return x ^ flags;
    }

    public static int Invalid(int x)
    {
        var owner = new AssemblyLoadContext("parcel", true);
        var image = Read(owner, "New.dll");
        var module = image.ManifestModule;
        int flags = 0;
        try { _ = module.ResolveType(0x0200FFFF); }
        catch (ArgumentOutOfRangeException) { flags |= 1; }
        try { _ = module.ResolveType(0x02000001); }
        catch (ArgumentException) { flags |= 2; }
        try { _ = module.GetType("Depot.Absent", true, false); }
        catch (TypeLoadException) { flags |= 4; }
        if (module.GetType("Depot.Absent") == null && module.GetType("Depot.Parcel")!.Assembly == image)
            flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Count()
    {
        int n = 0;
        foreach (var image in AppDomain.CurrentDomain.GetAssemblies())
            if (image.FullName == Old || image.FullName == New) ++n;
        return n;
    }

    private static int Drain()
    {
        for (int i = 0; i < 4; i++)
        {
            GC.Collect();
            GC.WaitForPendingFinalizers();
        }
        return Count();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Module Keep(string file)
    {
        var owner = new AssemblyLoadContext("parcel", true);
        var module = Read(owner, file).ManifestModule;
        owner.Unload();
        return module;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int CompareGenerations(int before)
    {
        var older = Keep("Old.dll");
        int flags = Drain() == before + 1 ? 1 : 0;
        var newer = Keep("New.dll");
        if (Drain() == before + 2 && older != newer) flags |= 2;
        var oldType = older.GetType("Depot.Parcel", true)!;
        var newType = newer.ResolveType(oldType.MetadataToken);
        if (oldType != newType && oldType.Assembly.FullName == Old && newType.Assembly.FullName == New)
            flags |= 4;
        return flags;
    }

    public static int Lifetime(int x)
    {
        int before = Drain();
        int flags = CompareGenerations(before);
        if (Drain() == before) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Module KeepImporter()
    {
        var owner = new AssemblyLoadContext("parcel", true);
        Read(owner, "New.dll");
        var caller = Read(owner, "First.dll").ManifestModule;
        _ = caller.ResolveType(First.Receipt);
        owner.Unload();
        return caller;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int CompareCallers(Module first, Module second, int before)
    {
        int flags = Drain() == before + 2 ? 1 : 0;
        if (first != second && first.ModuleVersionId == second.ModuleVersionId) flags |= 2;
        var a = first.ResolveType(First.Receipt);
        var b = second.ResolveType(First.Receipt);
        if (a != b && a.Module != b.Module && a.Module.ModuleVersionId == b.Module.ModuleVersionId &&
            a.Assembly.FullName == New && b.Assembly.FullName == New) flags |= 4;
        return flags;
    }

    // End the lifetime of the compiler-generated argument temporaries before
    // the final collection, even when the JIT uses conservative local lifetimes.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int PrepareCallers(int before)
        => CompareCallers(KeepImporter(), KeepImporter(), before);

    public static int OnlyArguments(int x)
    {
        int before = Drain();
        int flags = PrepareCallers(before);
        if (Drain() == before) flags |= 8;
        return x ^ flags;
    }

    public static int Member(int x)
    {
        var owner = new AssemblyLoadContext("parcel", true);
        var image = Read(owner, "First.dll");
        var type = image.GetType("Factory.Order", true)!;
        var method = type.GetMethod("Expected")!;
        int flags = method.Module == type.Module ? 1 : 0;
        if (method.DeclaringType == type && method.Module.Assembly == image) flags |= 2;
        if (method.MetadataToken == type.GetMethod("Expected")!.MetadataToken &&
            (method.MetadataToken >> 24) == 6) flags |= 4;
        if (method.Module.ResolveType(type.MetadataToken) == type) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        foreach (Func<int, int> test in new Func<int, int>[]
                 { Manifest, RoundTrip, Nested, Parallel, Version, Retry, Invalid, Lifetime, OnlyArguments, Member })
        {
            Console.Write("PrivateModules\t" + test.Method.Name);
            foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + test(x));
            Console.WriteLine();
        }
    }
}
