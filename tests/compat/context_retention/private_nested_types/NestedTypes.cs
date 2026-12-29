using System;
using System.IO;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

public static class NestedTypes
{
    private const string Outer = "Vessel.Container";
    private const string Packet = Outer + "+Packet";
    private const string First = "Shapes, Version=1.0.0.0, Culture=neutral, PublicKeyToken=null";
    private const string Later = "Shapes, Version=3.1.0.0, Culture=neutral, PublicKeyToken=null";
    private const string Relay = "Forward, Version=0.0.0.0, Culture=neutral, PublicKeyToken=null";

    private static Assembly Read(AssemblyLoadContext owner, string file)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(file)!;
        var image = owner.LoadFromStream(stream);
        stream.Close();
        return image;
    }

    public static int Nested(int x)
    {
        var owner = new AssemblyLoadContext("shape", true);
        var image = Read(owner, "Initial.dll");
        var outer = image.GetType(Outer, true)!;
        var visible = outer.GetNestedTypes();
        var hidden = outer.GetNestedTypes(BindingFlags.NonPublic);
        int flags = visible.Length == 5 && visible[0].Name == "IMark" && visible[3] == image.GetType(Packet) ? 1 : 0;
        if (hidden.Length == 1 && hidden[0].Name == "Hidden" && hidden[0].IsNestedPrivate &&
            hidden[0] == outer.GetNestedType("Hidden", BindingFlags.NonPublic)) flags |= 2;
        if (outer.GetNestedTypes(BindingFlags.NonPublic | BindingFlags.Public).Length == 6 &&
            outer.GetNestedTypes(BindingFlags.Instance | BindingFlags.Static).Length == 0) flags |= 4;
        var inner = visible[3].GetNestedTypes();
        if (inner.Length == 1 && inner[0].DeclaringType == visible[3] &&
            inner[0] == image.GetType(Packet + "+Seal") && inner[0].Module == image.ManifestModule) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Generic(int x)
    {
        var owner = new AssemblyLoadContext("shape", true);
        var image = Read(owner, "Initial.dll");
        var envelope = image.GetType(Outer + "+Envelope`1", true)!;
        var children = envelope.GetNestedTypes();
        var cell = image.ManifestModule.GetType(Outer + "+Envelope`1+Cell`1", true, false)!;
        int flags = children.Length == 2 && children[0] == cell && children[1].Name == "Bucket" ? 1 : 0;
        if (cell.IsGenericTypeDefinition && children[1].IsGenericType && children[1].ContainsGenericParameters &&
            envelope.IsGenericTypeDefinition) flags |= 2;
        if (envelope.GetNestedType("Cell") == null && envelope.GetNestedType("Vessel.Cell`1") == cell &&
            cell.DeclaringType == envelope && children[1].DeclaringType == envelope) flags |= 4;
        if (cell.Namespace == "Vessel" && cell.AssemblyQualifiedName == Outer + "+Envelope`1+Cell`1, " + First &&
            image.GetType(cell.FullName!) == cell) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Visible(int x)
    {
        var owner = new AssemblyLoadContext("shape", true);
        var image = Read(owner, "Initial.dll");
        var all = image.GetTypes();
        var exported = image.GetExportedTypes();
        var module = image.ManifestModule.GetTypes();
        int flags = all.Length == 16 && exported.Length == 11 && module.Length == all.Length ? 1 : 0;
        int wrong = 0;
        int publicCount = 0;
        for (int i = 0; i < all.Length; ++i)
        {
            if (all[i] != module[i] || all[i].Module != image.ManifestModule ||
                all[i] != image.GetType(all[i].FullName!)) ++wrong;
            if (all[i].IsVisible && all[i] == exported[publicCount]) ++publicCount;
        }
        if (wrong == 0 && publicCount == exported.Length) flags |= 2;
        if (!image.GetType("Vessel.Inner+Child")!.IsVisible && !image.GetType(Outer + "+Hidden+Seal")!.IsVisible)
            flags |= 4;
        if (image.GetType(Packet + "+Seal")!.IsVisible && exported[0].Name == "IMark" &&
            exported[0].Namespace == "Other") flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Scoped(int x)
    {
        var owner = new AssemblyLoadContext("shape", true);
        var image = Read(owner, "Later.dll");
        var caller = Read(owner, "Relay.dll");
        var child = caller.GetType("Bridge.Relay")!;
        var local = child.GetNestedTypes(BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.FlattenHierarchy);
        int flags = local.Length == 1 && local[0].Name == "Local" && local[0].Assembly == caller ? 1 : 0;
        if (child.GetNestedType("Seal") == null && child.GetNestedTypes(BindingFlags.NonPublic).Length == 0) flags |= 2;
        if (caller.ManifestModule.GetTypes().Length == 4 && child.GetInterfaces()[0].Assembly == image &&
            child.GetInterface("IBasic")!.Assembly.FullName == Later) flags |= 4;
        if (image.GetType(Outer)!.GetNestedTypes().Length == 6 &&
            image.GetType(Outer + "+Extra")!.DeclaringType == image.GetType(Outer)) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Interfaces(int x)
    {
        var owner = new AssemblyLoadContext("shape", true);
        var image = Read(owner, "Initial.dll");
        var packet = image.GetType(Packet)!;
        var ids = packet.GetInterfaces();
        int flags = ids.Length == 3 && ids[0].Name == "IGreen" && ids[1].Name == "IMark" &&
            ids[2].Name == "IBlue" ? 1 : 0;
        if (ids[1] == image.GetType(Outer + "+IMark") && ids[0].GetInterfaces()[0] == ids[1] &&
            ids[2].GetInterfaces()[0] == ids[1]) flags |= 2;
        if (ids[1].IsInterface && ids[1].IsNestedPublic && ids[1].GetInterfaces().Length == 0 &&
            ids[1].GetInterface("IMark") == null) flags |= 4;
        if (ids[0].DeclaringType == image.GetType(Outer) && ids[2].FullName == Outer + "+IBlue" &&
            ids[1] == packet.GetInterface("IMark")) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Qualified(int x)
    {
        var owner = new AssemblyLoadContext("shape", true);
        var image = Read(owner, "Later.dll");
        var child = Read(owner, "Relay.dll").GetType("Bridge.Relay")!;
        int flags = 0;
        try { _ = child.GetInterface("IMark"); }
        catch (AmbiguousMatchException) { flags |= 1; }
        if (child.GetInterface("Vessel.imark", true) == image.GetType(Outer + "+IMark") &&
            child.GetInterface("Other.IMark") == image.GetType("Other.IMark")) flags |= 2;
        if (child.GetInterface("VESSEL.IMark", true) == null && child.GetInterface("Vessel.imark") == null &&
            child.GetInterface(Outer + "+IMark") == null && child.GetInterface("Absent") == null) flags |= 4;
        try { _ = child.GetInterface(null!); }
        catch (ArgumentNullException) { flags |= 8; }
        owner.Unload();
        return x ^ flags;
    }

    public static int Inherited(int x)
    {
        var owner = new AssemblyLoadContext("shape", true);
        var image = Read(owner, "Initial.dll");
        var caller = Read(owner, "Relay.dll");
        var ids = caller.GetType("Bridge.Relay")!.GetInterfaces();
        var next = caller.GetType("Bridge.Next")!.GetInterfaces();
        int flags = ids.Length == 5 && ids[0].Name == "IGreen" && ids[1].Name == "IMark" &&
            ids[2].Name == "IBlue" && ids[3].Namespace == "Other" && ids[4].Name == "IBasic" ? 1 : 0;
        if (next.Length == 4 && next[0] == ids[2] && next[1] == ids[1] &&
            next[2] == ids[4] && next[3] == ids[0]) flags |= 2;
        if (next[0].Assembly == image && next[1].Module == image.ManifestModule &&
            next[3].AssemblyQualifiedName == Outer + "+IGreen, " + First) flags |= 4;
        if (next[2] == image.GetType("Vessel.IBasic") && next[0] == caller.GetType("Bridge.Tagged")!.GetInterface("IBlue"))
            flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Mutation(int x)
    {
        var owner = new AssemblyLoadContext("shape", true);
        var image = Read(owner, "Initial.dll");
        var packet = image.GetType(Packet)!;
        var child = packet.GetNestedTypes()[0];
        var first = packet.GetNestedTypes();
        first[0] = null!;
        int flags = packet.GetNestedTypes()[0] == child && first[0] == null ? 1 : 0;
        var second = packet.GetInterfaces();
        second[1] = packet;
        if (packet.GetInterfaces()[1] == image.GetType(Outer + "+IMark") && second[1] == packet) flags |= 2;
        var all = image.GetTypes();
        all[0] = child;
        if (image.GetTypes()[0] != child && image.ManifestModule.GetTypes()[0] == image.GetType("Other.IMark")) flags |= 4;
        if (child.GetInterfaces() == child.GetNestedTypes() && child.GetInterfaces() == image.GetType(Outer)!.GetInterfaces() &&
            child.GetInterfaces() != new Type[0]) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Independent(int x)
    {
        var left = new AssemblyLoadContext("same", true);
        var right = new AssemblyLoadContext("same", true);
        var first = Read(left, "Initial.dll");
        var second = Read(right, x < 0 ? "Initial.dll" : "Later.dll");
        var a = Read(left, "Relay.dll").GetType("Bridge.Relay")!;
        var b = Read(right, "Relay.dll").GetType("Bridge.Relay")!;
        Type[] aa, bb;
        using (left.EnterContextualReflection())
        {
            aa = a.GetInterfaces();
            bb = b.GetInterfaces();
        }
        int flags = aa[0].Assembly == first && bb[0].Assembly == second && aa[0] != bb[0] ? 1 : 0;
        if (aa[1] == first.GetType(Outer)!.GetNestedType("IMark") && bb[1] == second.GetType(Outer)!.GetNestedType("IMark"))
            flags |= 2;
        if (a.GetNestedTypes()[0] != b.GetNestedTypes()[0] && aa[1].Module != bb[1].Module) flags |= 4;
        if (aa[0].Assembly.FullName == First && bb[2].Assembly.FullName == (x < 0 ? First : Later)) flags |= 8;
        left.Unload();
        right.Unload();
        return x ^ flags;
    }

    public static int Version(int x)
    {
        var old = new AssemblyLoadContext("shapes", true);
        var fresh = new AssemblyLoadContext("shapes", true);
        _ = Read(old, "Initial.dll");
        var newer = Read(fresh, "Later.dll");
        var broken = Read(old, "Strict.dll");
        var valid = Read(fresh, "Strict.dll");
        int flags = 0;
        using (fresh.EnterContextualReflection())
        {
            try { _ = broken.GetType("Bridge.Relay", true); }
            catch (FileNotFoundException) { flags |= 1; }
        }
        var item = valid.GetType("Bridge.Relay")!;
        if (item.GetInterface("IGreen")!.Assembly == newer) flags |= 2;
        if (item.GetInterfaces()[4].Assembly.FullName == Later) flags |= 4;
        if (AssemblyLoadContext.CurrentContextualReflectionContext == null) flags |= 8;
        old.Unload();
        fresh.Unload();
        return x ^ flags;
    }

    public static int Retry(int x)
    {
        var owner = new AssemblyLoadContext("shape", true);
        var caller = Read(owner, "Relay.dll");
        int flags = caller.GetType("Bridge.Tagged") == null ? 1 : 0;
        try { _ = caller.GetType("Bridge.Tagged", true); }
        catch (FileNotFoundException) { flags |= 2; }
        var image = Read(owner, x < 0 ? "Initial.dll" : "Later.dll");
        if (x < 0)
        {
            var tagged = caller.GetType("Bridge.Tagged", true)!;
            var contracts = tagged.GetInterfaces();
            if (contracts.Length == 3 && contracts[0] == image.GetType(Outer + "+IBlue")) flags |= 4;
            if (contracts[1] == tagged.GetInterface("Vessel.IMark") && contracts[1].Assembly.FullName == First)
                flags |= 8;
        }
        else
        {
            // A prior failed bind distinguishes this from a compatible
            // newer version that was present before the first request.
            if (caller.GetType("Bridge.Tagged") == null && image.GetType(Outer + "+Extra") != null) flags |= 4;
            try { _ = caller.GetType("Bridge.Relay", true); }
            catch (FileNotFoundException) { flags |= 8; }
        }
        owner.Unload();
        return x ^ flags;
    }

    public static int Extensions(int x)
    {
        var owner = new AssemblyLoadContext("shape", true);
        var image = Read(owner, "Initial.dll");
        var packet = image.GetType(Packet)!;
        var nested = TypeExtensions.GetNestedTypes(packet, BindingFlags.Public);
        var hidden = TypeExtensions.GetNestedTypes(packet, BindingFlags.NonPublic);
        var contracts = TypeExtensions.GetInterfaces(packet);
        int flags = nested.Length == 1 && nested[0] == packet.GetNestedTypes()[0] ? 1 : 0;
        if (hidden.Length == 1 && hidden[0] == packet.GetNestedType("Secret", BindingFlags.NonPublic)) flags |= 2;
        if (contracts.Length == 3 && contracts[1] == packet.GetInterface("Vessel.IMark")) flags |= 4;
        if (TypeExtensions.GetInterfaces(nested[0]) == hidden[0].GetNestedTypes()) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Count()
    {
        int n = 0;
        foreach (var image in AppDomain.CurrentDomain.GetAssemblies())
            if (image.FullName == First || image.FullName == Later || image.FullName == Relay) ++n;
        return n;
    }

    private static int Drain()
    {
        for (int i = 0; i < 4; ++i)
        {
            GC.Collect();
            GC.WaitForPendingFinalizers();
        }
        return Count();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Check(int before)
    {
        var types = new Type[2];
        Keep(types);
        int flags = Drain() == before + 2 ? 1 : 0;
        if (types[0].Assembly.FullName == Later && types[1].Assembly.FullName == Relay) flags |= 2;
        if (types[0].DeclaringType!.GetNestedTypes()[0] == types[0] &&
            types[1].DeclaringType!.GetInterface("Vessel.IMark") == types[0]) flags |= 4;
        return flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Keep(Type[] types)
    {
        var owner = new AssemblyLoadContext("shape", true);
        _ = Read(owner, "Later.dll");
        var type = Read(owner, "Relay.dll").GetType("Bridge.Relay")!;
        types[0] = type.GetInterfaces()[1];
        types[1] = type.GetNestedTypes()[0];
        owner.Unload();
    }

    public static int Lifetime(int x)
    {
        int before = Drain();
        int flags = Check(before);
        if (Drain() == before) flags |= 8;
        return x ^ flags;
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        foreach (Func<int, int> test in new Func<int, int>[]
                 { Nested, Generic, Visible, Scoped, Interfaces, Qualified, Inherited, Mutation, Independent, Version,
                   Retry, Extensions, Lifetime })
        {
            Console.Write("NestedTypes\t" + test.Method.Name);
            foreach (int input in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + test(input));
            Console.WriteLine();
        }
    }
}
