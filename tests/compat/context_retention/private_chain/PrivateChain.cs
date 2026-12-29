using System;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

public static class PrivateChain
{
    private static Func<int, int> held;

    private static Assembly Load(AssemblyLoadContext owner, string resource)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(resource);
        var image = owner.LoadFromStream(stream);
        stream.Close();
        return image;
    }

    private static Func<int, int> Bind(Assembly image, string type, string method) =>
        (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), image.GetType(type, true), method);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static TypeInitializationException Failure(Assembly image, string type, string method)
    {
        try { Bind(image, type, method); }
        catch (TypeInitializationException error) { return error; }
        return null;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Count()
    {
        int count = 0;
        foreach (var image in AppDomain.CurrentDomain.GetAssemblies())
        {
            if (!image.IsCollectible) continue;
            string name = image.GetName().Name;
            if (name == "GraphHead" || name == "GraphBridge" || name == "GraphTail" || name == "GraphReader")
                ++count;
        }
        return count;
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
    private static int Pair(int n)
    {
        var left = new AssemblyLoadContext("same", true);
        var right = new AssemblyLoadContext("same", true);
        var a = Load(left, "Head.dll");
        var c = Load(right, "Tail.dll");
        Load(left, "Bridge.dll");
        Load(right, "Bridge.dll");
        var otherC = Load(left, "Tail.dll");
        var otherA = Load(right, "Head.dll");
        var first = Bind(a, "Head", "Read");
        var second = Bind(c, "Tail", "Read");
        int mask = first(n) == (n ^ 1242001) && second(n) == (n ^ 3057001) ? 1 : 0;
        if (Bind(otherC, "Tail", "Peek")(n) == (n ^ 1037000)) mask |= 2;
        if (Bind(otherA, "Head", "Peek")(n) == (n ^ 1205000)) mask |= 4;
        left.Unload();
        right.Unload();
        if (Drain() == 6 && second(n) == (n ^ 3057002) && first(n) == (n ^ 1242002)) mask |= 8;
        return mask;
    }

    public static int Isolated(int n)
    {
        int mask = Pair(n);
        return n ^ (Drain() == 0 ? mask | 16 : mask);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Faults(int n, bool module)
    {
        var left = new AssemblyLoadContext("same", true);
        var right = new AssemblyLoadContext("same", true);
        string resource = module ? "ModuleFault.dll" : "CallFault.dll";
        var a = Load(left, "Head.dll");
        var b = Load(left, "Bridge.dll");
        var c = Load(left, resource);
        var other = Load(right, "Head.dll");
        Load(right, "Bridge.dll");
        Load(right, resource);
        var failure = Failure(a, "Head", "Read");
        var separate = Failure(other, "Head", "Peek");
        int mask = failure != null && separate != null && failure.TypeName == "<Module>" ? 1 : 0;
        if (failure != null && separate != null && !ReferenceEquals(failure, separate) &&
            !ReferenceEquals(failure.InnerException, separate.InnerException)) mask |= 2;
        if (module)
        {
            var cause = Failure(c, "Tail", "Peek");
            if (cause != null && ReferenceEquals(failure.InnerException, cause) &&
                cause.InnerException is DivideByZeroException) mask |= 4;
        }
        else if (failure.InnerException is DivideByZeroException &&
                 Bind(c, "Tail", "Read")(n) == (n ^ 1037001)) mask |= 4;
        if (Bind(b, "Bridge", "Read")(n) == (n ^ 1002001)) mask |= 8;
        left.Unload();
        right.Unload();
        if (Drain() == 6 && ReferenceEquals(failure, Failure(a, "Head", "Peek")) &&
            ReferenceEquals(separate, Failure(other, "Head", "Read"))) mask |= 16;
        return mask;
    }

    public static int ModuleFault(int n)
    {
        int mask = Faults(n, true);
        return n ^ (Drain() == 0 ? mask | 32 : mask);
    }

    public static int CallFault(int n)
    {
        int mask = Faults(n, false);
        return n ^ (Drain() == 0 ? mask | 32 : mask);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static TypeInitializationException ReadFailure(Func<int, int> reader)
    {
        try { reader(0); }
        catch (TypeInitializationException failure) { return failure; }
        return null;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Trigger(int n)
    {
        var left = new AssemblyLoadContext("same", true);
        var right = new AssemblyLoadContext("same", true);
        var first = Bind(Load(left, "Reader.dll"), "Reader", "Read");
        var second = Bind(Load(right, "Reader.dll"), "Reader", "Read");
        Load(left, "Tail.dll");
        Load(left, "Bridge.dll");
        Load(left, "Head.dll");
        Load(right, "Head.dll");
        Load(right, "Bridge.dll");
        var tail = Load(right, "ModuleFault.dll");
        int mask = first(n) == (n ^ 2057) ? 1 : 0;
        var failure = ReadFailure(second);
        if (failure != null && failure.TypeName == "<Module>" &&
            failure.InnerException is DivideByZeroException) mask |= 2;
        if (failure != null && ReferenceEquals(failure, Failure(tail, "Tail", "Peek"))) mask |= 4;
        left.Unload();
        right.Unload();
        if (Drain() == 8 && ReferenceEquals(failure, ReadFailure(second)) && first(n) == (n ^ 2057)) mask |= 8;
        return mask;
    }

    public static int Field(int n)
    {
        int mask = Trigger(n);
        return n ^ (Drain() == 0 ? mask | 16 : mask);
    }

    public static int Save(int n)
    {
        held = null;
        int mask = Drain() == 0 ? 1 : 0;
        var owner = new AssemblyLoadContext("same", true);
        Load(owner, "Bridge.dll");
        Load(owner, "Tail.dll");
        var image = Load(owner, "Head.dll");
        if (Bind(image, "Head", "Read")(n) == (n ^ 1242001)) mask |= 2;
        held = Bind(image, "Head", "Peek");
        owner.Unload();
        return n ^ mask;
    }

    public static int Recall(int n)
    {
        int mask = Drain() == 3 ? 1 : 0;
        var owner = new AssemblyLoadContext("same", true);
        Load(owner, "Bridge.dll");
        Load(owner, "ModuleFault.dll");
        var failure = Failure(Load(owner, "Head.dll"), "Head", "Read");
        if (failure != null && failure.InnerException is TypeInitializationException) mask |= 2;
        owner.Unload();
        if (held(n) == (n ^ 1242001)) mask |= 4;
        return n ^ mask;
    }

    public static int Drop(int n)
    {
        held = null;
        return n ^ (Drain() == 0 ? 1 : 0);
    }

    public static int SaveFailure(int n)
    {
        held = null;
        int mask = Drain() == 0 ? 1 : 0;
        var owner = new AssemblyLoadContext("same", true);
        Load(owner, "Head.dll");
        Load(owner, "Bridge.dll");
        Load(owner, "ModuleFault.dll");
        held = Bind(Load(owner, "Reader.dll"), "Reader", "Read");
        var failure = ReadFailure(held);
        if (failure != null && failure.InnerException is DivideByZeroException) mask |= 2;
        owner.Unload();
        return n ^ mask;
    }

    public static int RecallFailure(int n)
    {
        int mask = Drain() == 4 ? 1 : 0;
        var before = ReadFailure(held);
        if (before != null && before.InnerException is DivideByZeroException) mask |= 2;
        var owner = new AssemblyLoadContext("same", true);
        Load(owner, "Head.dll");
        Load(owner, "Bridge.dll");
        Load(owner, "Tail.dll");
        var fresh = Bind(Load(owner, "Reader.dll"), "Reader", "Read");
        if (fresh(n) == (n ^ 2057)) mask |= 4;
        owner.Unload();
        if (ReferenceEquals(before, ReadFailure(held))) mask |= 8;
        return n ^ mask;
    }

    public static int Collect(int n)
    {
        var owner = new AssemblyLoadContext("same", true);
        Load(owner, "Bridge.dll");
        Load(owner, "Collect.dll");
        var read = Bind(Load(owner, "Head.dll"), "Head", "Read");
        owner.Unload();
        return read(n);
    }

    private static void Row(Func<int, int> method)
    {
        int[] args = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine($"PrivateChain\t{method.Method.Name}\t{string.Join('\t', Array.ConvertAll(args, method.Invoke))}");
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Row(Isolated);
        Row(ModuleFault);
        Row(CallFault);
        Row(Field);
        Row(Save);
        Row(Recall);
        Row(Drop);
        Row(SaveFailure);
        Row(RecallFailure);
        Row(Drop);
        Row(Isolated);
        Row(Collect);
    }
}
