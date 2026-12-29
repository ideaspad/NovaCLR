using System;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

public static class Overloads
{
    private const BindingFlags Exact = BindingFlags.Public | BindingFlags.Static | BindingFlags.ExactBinding;
    private const string Root = "Fleet.Hub+";

    private static Assembly Read(AssemblyLoadContext owner, string file)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(file)!;
        var image = owner.LoadFromStream(stream);
        stream.Close();
        return image;
    }

    private static Type[] Types(Type t) => t.GetInterfaces()[0].GetGenericArguments();
    private static Type[] Reverse(Type[] t) => new[] { t[1], t[0] };
    private static Type[] One(Type t) => new[] { t };

    public static int Methods(int x)
    {
        var owner = new AssemblyLoadContext("same", true);
        var parts = Read(owner, x < 0 ? "First.dll" : "Later.dll");
        var image = Read(owner, "Dispatch.dll");
        var gate = image.GetType("Yard.Gate")!;
        var form = Types(gate);
        var a = gate.GetMethod("Send", form)!;
        var b = gate.GetMethod("Send", Reverse(form))!;
        int flags = a != b && a.MetadataToken != b.MetadataToken && a.DeclaringType == gate ? 1 : 0;
        if (a == gate.GetMethod("Send", Exact, form) && a.Module == image.ManifestModule) flags |= 2;
        form[0] = form[1];
        if (gate.GetMethod("Send", form) == null) flags |= 4;
        form[1] = parts.GetType(Root + "Left")!;
        if (gate.GetMethod("Send", form) == b && gate.GetMethod("Send", Types(gate)) == a) flags |= 8;
        owner.Unload();
        return x ^ flags ^ (a.MetadataToken << 4) ^ (b.MetadataToken << 12);
    }

    public static int Constructors(int x)
    {
        var owner = new AssemblyLoadContext("same", true);
        _ = Read(owner, "First.dll");
        var image = Read(owner, "Dispatch.dll");
        var gate = image.GetType("Yard.Gate")!;
        var form = Types(gate);
        var a = gate.GetConstructor(form)!;
        var b = gate.GetConstructor(Reverse(form))!;
        int flags = a != b && a.MetadataToken != b.MetadataToken && a.Module == image.ManifestModule ? 1 : 0;
        if (a.DeclaringType == gate && gate.GetConstructor(new Type[0])!.MetadataToken != b.MetadataToken) flags |= 2;
        if (gate.GetConstructor(One(form[0])) == null && gate.GetConstructor(
                BindingFlags.NonPublic | BindingFlags.Instance, One(form[0])) != null) flags |= 4;
        if (gate.GetConstructor(BindingFlags.Public | BindingFlags.Instance | BindingFlags.ExactBinding, form) == a)
            flags |= 8;
        owner.Unload();
        return x ^ flags ^ (a.MetadataToken << 4) ^ (b.MetadataToken << 12);
    }

    public static int Arrays(int x)
    {
        var owner = new AssemblyLoadContext("same", true);
        var parts = Read(owner, "Later.dll");
        var image = Read(owner, "Dispatch.dll");
        var gate = image.GetType("Yard.Gate")!;
        var form = Types(gate);
        form[0] = form[0].MakeArrayType();
        form[1] = parts.GetType(Root + "Right[,]")!;
        var method = gate.GetMethod("Send", Exact, form)!;
        int flags = method.Module == image.ManifestModule && method == gate.GetMethod("Send", form) ? 1 : 0;
        if (gate.GetMethod("Send", Reverse(form)) == null) flags |= 2;
        form[1] = parts.GetType(Root + "Right[]")!;
        if (gate.GetMethod("Send", form) == null) flags |= 4;
        var args = Types(image.GetType("Yard.Carrier")!);
        if (gate.GetMethod("Wrap", One(args[0]))!.MetadataToken != gate.GetMethod("Wrap", One(args[1]))!.MetadataToken)
            flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Visibility(int x)
    {
        var owner = new AssemblyLoadContext("same", true);
        _ = Read(owner, "First.dll");
        var gate = Read(owner, "Dispatch.dll").GetType("Yard.Gate")!;
        var form = Types(gate);
        int flags = gate.GetMethod("Send", One(form[0])) != null && gate.GetMethod("Send", Exact, One(form[0])) == null ? 1 : 0;
        if (gate.GetMethod("Send", One(form[1])) == null &&
            gate.GetMethod("Send", BindingFlags.NonPublic | BindingFlags.Static, One(form[1])) != null) flags |= 2;
        if (gate.GetMethod("Send", new Type[0]) != null && gate.GetMethod("Absent", form) == null) flags |= 4;
        if (gate.GetMethod("Sum", One(typeof(int)))!.MetadataToken !=
            gate.GetMethod("Sum", new[] { typeof(int), typeof(int) })!.MetadataToken) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Isolation(int x)
    {
        var left = new AssemblyLoadContext("same", true);
        var right = new AssemblyLoadContext("same", true);
        _ = Read(left, "First.dll");
        _ = Read(right, x < 0 ? "First.dll" : "Later.dll");
        var a = Read(left, "Dispatch.dll").GetType("Yard.Gate")!;
        var b = Read(right, "Dispatch.dll").GetType("Yard.Gate")!;
        var form = Types(a);
        var other = Types(b);
        var first = a.GetMethod("Send", form)!;
        var second = b.GetMethod("Send", other)!;
        int flags = first != second && first.MetadataToken == second.MetadataToken ? 1 : 0;
        if (a.GetMethod("Send", other) == null && b.GetConstructor(form) == null) flags |= 2;
        form[0] = other[0];
        if (a.GetMethod("Send", Exact, form) == null && b.GetConstructor(form) == null) flags |= 4;
        form[1] = other[1];
        if (b.GetMethod("Send", form) == second && first.DeclaringType != second.DeclaringType) flags |= 8;
        left.Unload();
        right.Unload();
        return x ^ flags;
    }

    public static int Nearest(int x)
    {
        var owner = new AssemblyLoadContext("same", true);
        var parts = Read(owner, x < 0 ? "First.dll" : "Later.dll");
        var picker = Read(owner, "Dispatch.dll").GetType("Yard.Picker")!;
        var leaf = parts.GetType(Root + "Left")!;
        var mid = parts.GetType(Root + "Mid")!;
        var best = picker.GetMethod("Choose", Exact, One(mid))!;
        int flags = picker.GetMethod("Choose", One(leaf)) == best &&
                    picker.GetMethod("Choose", Exact, One(leaf)) == null ? 1 : 0;
        if (picker.GetConstructor(One(leaf)) == picker.GetConstructor(One(mid))) flags |= 2;
        if (picker.GetMethod("Mark", One(leaf)) != null && picker.GetMethod("Mark", Exact, One(leaf)) == null)
            flags |= 4;
        var array = One(leaf.MakeArrayType());
        if (picker.GetMethod("Vector", array) == picker.GetMethod("Vector", Exact, One(mid.MakeArrayType())) &&
            picker.GetMethod("Vector", Exact, array) == null) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Primitives(int x)
    {
        var owner = new AssemblyLoadContext("same", true);
        var scalar = Read(owner, "Dispatch.dll").GetType("Yard.Scalar")!;
        var types = new[] { typeof(int) };
        var a = scalar.GetMethod("Pick", Exact, types)!;
        var b = scalar.GetMethod("Pick", Exact, new[] { typeof(long) })!;
        int flags = a != b && a == scalar.GetMethod("Pick", types) ? 1 : 0;
        var ctor = scalar.GetConstructor(types)!;
        types[0] = typeof(short);
        if (scalar.GetMethod("Pick", types) == a && scalar.GetMethod("Pick", Exact, types) == null &&
            scalar.GetConstructor(types) == ctor) flags |= 2;
        types[0] = typeof(uint);
        if (scalar.GetMethod("Pick", types) == b && scalar.GetConstructor(types) != ctor) flags |= 4;
        types[0] = typeof(double);
        if (scalar.GetMethod("Pick", types) == null &&
            scalar.GetConstructor(BindingFlags.Static | BindingFlags.NonPublic, new Type[0]) != null) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Retry(int x)
    {
        var owner = new AssemblyLoadContext("same", true);
        _ = Read(owner, "First.dll");
        var gate = Read(owner, "Dispatch.dll").GetType("Yard.Gate")!;
        var form = Types(gate);
        int flags = 0;
        try { _ = gate.GetMethod(null!, form); }
        catch (ArgumentNullException e) { if (e.ParamName == "name") flags |= 1; }
        try { _ = gate.GetConstructor(null!); }
        catch (ArgumentNullException e) { if (e.ParamName == "types") flags |= 2; }
        form[1] = null!;
        try { _ = gate.GetMethod("NoSuch", form); }
        catch (ArgumentNullException e) { if (e.ParamName == "types") flags |= 4; }
        form[1] = Types(gate)[1];
        if (gate.GetMethod("Send", form) != null && gate.GetConstructor(form) != null) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Drain()
    {
        for (int i = 0; i < 4; ++i) { GC.Collect(); GC.WaitForPendingFinalizers(); }
        int n = 0;
        foreach (var a in AppDomain.CurrentDomain.GetAssemblies())
            if (a.FullName == "Dispatch, Version=0.0.0.0, Culture=neutral, PublicKeyToken=null" ||
                a.FullName == "Parts, Version=1.0.0.0, Culture=neutral, PublicKeyToken=null") n++;
        return n;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Inspect(int before)
    {
        var owner = new AssemblyLoadContext("same", true);
        _ = Read(owner, "First.dll");
        var gate = Read(owner, "Dispatch.dll").GetType("Yard.Gate")!;
        var ctor = gate.GetConstructor(Types(gate))!;
        owner.Unload();
        int flags = Drain() == before + 2 && ctor.IsCollectible ? 1 : 0;
        var type = ctor.DeclaringType!;
        if (type.GetConstructor(Types(type)) == ctor && type.Module == ctor.Module) flags |= 2;
        if (type.GetMethod("Send", Types(type))!.DeclaringType == type) flags |= 4;
        return flags;
    }

    public static int Lifetime(int x)
    {
        int before = Drain();
        int flags = Inspect(before);
        if (Drain() == before) flags |= 8;
        return x ^ flags;
    }

    public static int ClosedMethods(int x)
    {
        var owner = new AssemblyLoadContext("same", true);
        _ = Read(owner, x < 0 ? "First.dll" : "Later.dll");
        var image = Read(owner, "Dispatch.dll");
        var stores = Types(image.GetType("Yard.Stores")!);
        var a = stores[0];
        var b = stores[1];
        var form = a.GetGenericArguments();
        var left = a.GetMethod("Send", form)!;
        var right = b.GetMethod("Send", b.GetGenericArguments())!;
        int flags = left != right && left.MetadataToken == right.MetadataToken &&
                    left.DeclaringType == a && right.ReflectedType == b ? 1 : 0;
        if (a.GetMethod("Send", Exact, form) == left && a.GetMethod("Send", Reverse(form)) != left &&
            b.GetMethod("Send", form) != right) flags |= 2;
        if (left.HasSameMetadataDefinitionAs(right) && left.Module == image.ManifestModule &&
            left.Name == "Send" && a.GetMethod("Send", One(form[0])) == null) flags |= 4;
        var hidden = BindingFlags.NonPublic | BindingFlags.Static;
        if (a.GetMethod("Send", hidden, One(form[0])) != null && b.GetMethod("Send", hidden, One(form[0])) == null)
            flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int ClosedConstructors(int x)
    {
        var owner = new AssemblyLoadContext("same", true);
        _ = Read(owner, x < 0 ? "First.dll" : "Later.dll");
        var image = Read(owner, "Dispatch.dll");
        var stores = Types(image.GetType("Yard.Stores")!);
        var a = stores[0];
        var b = stores[1];
        var form = a.GenericTypeArguments;
        var left = a.GetConstructor(form)!;
        var right = b.GetConstructor(Reverse(form))!;
        int flags = left != right && left.MetadataToken == right.MetadataToken &&
                    left.ReflectedType == a && right.DeclaringType == b ? 1 : 0;
        if (a.GetConstructor(BindingFlags.Public | BindingFlags.Instance | BindingFlags.ExactBinding, form) == left &&
            a.GetConstructor(Reverse(form)) != left && b.GetConstructor(form) != right) flags |= 2;
        if (left.HasSameMetadataDefinitionAs(right) && left.Module == image.ManifestModule &&
            left.Name == ".ctor" && a.GetConstructor(One(form[0])) == null) flags |= 4;
        var hidden = BindingFlags.NonPublic | BindingFlags.Instance;
        if (a.GetConstructor(hidden, One(form[0])) != null && b.GetConstructor(hidden, One(form[0])) == null)
            flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int ClosedParameters(int x)
    {
        var owner = new AssemblyLoadContext("same", true);
        var parts = Read(owner, x < 0 ? "First.dll" : "Later.dll");
        var image = Read(owner, "Dispatch.dll");
        var stores = Types(image.GetType("Yard.Stores")!);
        var a = stores[0];
        var wrap = Types(image.GetType("Yard.Carrier")!);
        var form = new[] { a.GetGenericArguments()[0].MakeArrayType(), wrap[0] };
        var method = a.GetMethod("Send", Exact, form)!;
        var ctor = a.GetConstructor(form)!;
        int flags = method.DeclaringType == a && ctor.DeclaringType == a ? 1 : 0;
        form[1] = wrap[1];
        if (a.GetMethod("Send", form) == null && a.GetConstructor(form) == null) flags |= 2;
        form[1] = parts.GetType(Root + "Right[,]")!;
        if (a.GetMethod("Pair", Exact, form) != null && stores[1].GetMethod("Pair", form) == null) flags |= 4;
        form[1] = wrap[0];
        if (a.GetConstructor(form) == ctor && a.GetMethod("Send", form) == method) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int ClosedScalars(int x)
    {
        var owner = new AssemblyLoadContext("same", true);
        _ = Read(owner, "First.dll");
        var image = Read(owner, "Dispatch.dll");
        var stores = Types(image.GetType("Yard.Numbers")!);
        var a = stores[0];
        var b = stores[1];
        var form = new[] { typeof(int), typeof(long) };
        var left = a.GetMethod("Head", Exact, One(typeof(int)))!;
        var right = b.GetMethod("Head", Exact, One(typeof(long)))!;
        int flags = left != right && left.HasSameMetadataDefinitionAs(right) ? 1 : 0;
        if (a.GetMethod("Head", One(typeof(short))) == left && b.GetMethod("Head", One(typeof(uint))) == right)
            flags |= 2;
        var ctor = a.GetConstructor(form)!;
        form[0] = typeof(short);
        if (a.GetConstructor(form) == ctor && b.GetConstructor(form) != ctor && ctor.DeclaringType == a) flags |= 4;
        if (a.GetMethod("Head", Exact, One(typeof(short))) == null &&
            b.GetMethod("Head", One(typeof(double))) == null) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int ClosedIsolation(int x)
    {
        var left = new AssemblyLoadContext("same", true);
        var right = new AssemblyLoadContext("same", true);
        _ = Read(left, "First.dll");
        _ = Read(right, x < 0 ? "First.dll" : "Later.dll");
        var a = Types(Read(left, "Dispatch.dll").GetType("Yard.Stores")!)[0];
        var b = Types(Read(right, "Dispatch.dll").GetType("Yard.Stores")!)[0];
        var form = a.GetGenericArguments();
        var other = b.GetGenericArguments();
        var first = a.GetMethod("Send", form)!;
        var second = b.GetMethod("Send", other)!;
        int flags = first != second && first.MetadataToken == second.MetadataToken &&
                    !first.HasSameMetadataDefinitionAs(second) ? 1 : 0;
        if (a.GetMethod("Send", other) == null && b.GetConstructor(form) == null) flags |= 2;
        form[0] = other[0];
        if (a.GetMethod("Send", Exact, form) == null && b.GetConstructor(form) == null) flags |= 4;
        form[1] = other[1];
        if (b.GetMethod("Send", form) == second && first.DeclaringType != second.DeclaringType) flags |= 8;
        left.Unload();
        right.Unload();
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int InspectClosed(int before)
    {
        var owner = new AssemblyLoadContext("same", true);
        _ = Read(owner, "First.dll");
        var store = Types(Read(owner, "Dispatch.dll").GetType("Yard.Stores")!)[0];
        var ctor = store.GetConstructor(store.GetGenericArguments())!;
        owner.Unload();
        int flags = Drain() == before + 2 && ctor.IsCollectible ? 1 : 0;
        var type = ctor.DeclaringType!;
        if (type.GetConstructor(type.GetGenericArguments()) == ctor && type.Module == ctor.Module) flags |= 2;
        if (type.GetMethod("Send", type.GetGenericArguments())!.DeclaringType == type) flags |= 4;
        return flags;
    }

    public static int ClosedLifetime(int x)
    {
        int before = Drain();
        int flags = InspectClosed(before);
        if (Drain() == before) flags |= 8;
        return x ^ flags;
    }

    public static int ClosedKeys(int x)
    {
        var owner = new AssemblyLoadContext("same", true);
        _ = Read(owner, "First.dll");
        var stores = Types(Read(owner, "Dispatch.dll").GetType("Yard.Stores")!);
        var a = stores[0];
        var b = stores[1];
        var args = a.GetGenericArguments();
        var first = a.GetMethod("取值目标甲", args)!;
        var second = b.GetMethod("取值目标乙", Exact, args)!;
        int flags = first.Name == "取值目标甲" && second.Name == "取值目标乙" ? 1 : 0;
        if (b.GetMethod("取值目标甲", args) == null && a.GetMethod("取值目标乙", args) == null) flags |= 2;
        if (a.GetMethod("", args) == null && a.GetMethod("取值目标", args) == null) flags |= 4;
        args[0] = args[1];
        if (a.GetMethod("取值目标甲", args) == null &&
            a.GetMethod("取值目标甲", a.GetGenericArguments()) == first) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }


    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        foreach (Func<int,int> test in new Func<int,int>[] { Methods, Constructors, Arrays, Visibility, Isolation,
                                                           Nearest, Primitives, Retry, Lifetime, ClosedMethods,
                                                           ClosedConstructors, ClosedParameters, ClosedScalars,
                                                           ClosedIsolation, ClosedLifetime, ClosedKeys })
        {
            Console.Write("Overloads\t" + test.Method.Name);
            foreach (int input in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + test(input));
            Console.WriteLine();
        }
    }
}
