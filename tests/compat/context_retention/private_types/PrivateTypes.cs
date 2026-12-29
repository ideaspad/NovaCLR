using System;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

public static class PrivateTypes
{
    private static Func<int, int> held;

    private static Assembly Load(AssemblyLoadContext owner, string name)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(name);
        var image = owner.LoadFromStream(stream);
        stream.Close();
        return image;
    }

    private static Func<int, int> Bind(Assembly image, string type, string method) =>
        (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), image.GetType(type, true), method);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static TypeInitializationException Fault(Func<int, int> call)
    {
        try { call(2); }
        catch (TypeInitializationException failure) { return failure; }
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
            if (name == "TypeAccess" || name == "TypeStore" || name == "TypeRelay") ++count;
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
    private static int Cycle(int n)
    {
        var left = new AssemblyLoadContext("equal", true);
        var right = new AssemblyLoadContext("equal", true);
        var a = Load(left, "Access.dll");
        var b = Load(right, "Access.dll");
        var ordinary = Bind(a, "Access", "Read");
        var closed = Bind(b, "Access", "Int");
        var one = Load(left, "Store.dll");
        var two = Load(right, "Store.dll");
        // Entering Regular first exposes Number=5 to Cell<int>. Entering Cell<int>
        // first exposes its default Value=0 to Regular before Number reaches 12.
        int mask = ordinary(n) == (n ^ 12) && closed(n) == (n ^ 121) ? 1 : 0;
        if (Bind(one, "Ledger", "Snapshot")(n) == (n ^ 51) &&
            Bind(two, "Ledger", "Snapshot")(n) == n) mask |= 2;
        if (Bind(a, "Access", "Int")(n) == (n ^ 51) && Bind(a, "Access", "Long")(n) == (n ^ 122))
            mask |= 4;
        if (Bind(a, "Access", "Edit")(n) == (n ^ 13) && Bind(b, "Access", "Read")(n) == (n ^ 12))
            mask |= 8;
        if (Bind(a, "Access", "Unsigned")(n) == (n ^ 133) &&
            Bind(a, "Access", "Text")(n) == (n ^ 134)) mask |= 128;
        if (Bind(one, "Ledger", "State")(n) == (n ^ 11400) &&
            Bind(two, "Ledger", "State")(n) == (n ^ 11100)) mask |= 16;
        left.Unload();
        right.Unload();
        if (Drain() == 4 && ordinary(n) == (n ^ 13) && closed(n) == (n ^ 121)) mask |= 32;
        return mask;
    }

    public static int Isolated(int n)
    {
        int mask = Cycle(n);
        return n ^ (Drain() == 0 ? mask | 64 : mask);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Failures(int n)
    {
        var left = new AssemblyLoadContext("equal", true);
        var right = new AssemblyLoadContext("equal", true);
        var a = Load(left, "Access.dll");
        var b = Load(right, "Access.dll");
        var one = Load(left, "Store.dll");
        Load(right, "Store.dll");
        var nested = Bind(a, "Access", "Nested");
        var first = Fault(nested);
        var direct = Fault(Bind(a, "Access", "Direct"));
        var sibling = Fault(Bind(a, "Access", "Sibling"));
        var other = Fault(Bind(b, "Access", "Nested"));
        int mask = direct != null && direct.TypeName == "Broken" &&
                   direct.InnerException is DivideByZeroException ? 1 : 0;
        if (first != null && first.TypeName == "Wrapped`1" && ReferenceEquals(first.InnerException, direct))
            mask |= 2;
        if (sibling != null && !ReferenceEquals(first, sibling) && ReferenceEquals(sibling.InnerException, direct))
            mask |= 4;
        if (other != null && !ReferenceEquals(first, other) && !ReferenceEquals(other.InnerException, direct))
            mask |= 8;
        // Repair the input. A failed type must keep its original failure.
        Bind(a, "Access", "Set")(1);
        if (ReferenceEquals(direct, Fault(Bind(one, "Ledger", "Local"))) &&
            ReferenceEquals(first, Fault(Bind(one, "Ledger", "Nested")))) mask |= 16;
        if (Bind(one, "Ledger", "State")(n) == (n ^ 10012)) mask |= 32;
        left.Unload();
        right.Unload();
        if (Drain() == 4 && ReferenceEquals(first, Fault(nested)) &&
            ReferenceEquals(other, Fault(Bind(b, "Access", "Nested")))) mask |= 64;
        return mask;
    }

    public static int Cached(int n)
    {
        int mask = Failures(n);
        return n ^ (Drain() == 0 ? mask | 128 : mask);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Forward(int n)
    {
        var owner = new AssemblyLoadContext("equal", true);
        var read = Bind(Load(owner, "Relay.dll"), "Relay", "Read");
        var access = Load(owner, "Access.dll");
        var store = Load(owner, "Store.dll");
        var outer = Fault(read);
        var nested = Fault(Bind(access, "Access", "Nested"));
        var leaf = Fault(Bind(store, "Ledger", "Local"));
        int mask = outer != null && outer.TypeName == "Middle" && ReferenceEquals(outer.InnerException, nested) ? 1 : 0;
        if (nested != null && leaf != null && ReferenceEquals(nested.InnerException, leaf) &&
            leaf.InnerException is DivideByZeroException) mask |= 2;
        owner.Unload();
        if (Drain() == 3 && ReferenceEquals(outer, Fault(read))) mask |= 4;
        if (Bind(store, "Ledger", "State")(n) == (n ^ 10011)) mask |= 8;
        return mask;
    }

    public static int Transitive(int n)
    {
        int mask = Forward(n);
        return n ^ (Drain() == 0 ? mask | 16 : mask);
    }

    public static int Save(int n)
    {
        held = null;
        int mask = Drain() == 0 ? 1 : 0;
        var owner = new AssemblyLoadContext("equal", true);
        Load(owner, "Store.dll");
        held = Bind(Load(owner, "Access.dll"), "Access", "Nested");
        var failure = Fault(held);
        if (failure != null && failure.InnerException is TypeInitializationException cause &&
            cause.InnerException is DivideByZeroException) mask |= 2;
        owner.Unload();
        return n ^ mask;
    }

    public static int Reload(int n)
    {
        int mask = Drain() == 2 ? 1 : 0;
        var before = Fault(held);
        var owner = new AssemblyLoadContext("equal", true);
        var image = Load(owner, "Access.dll");
        var store = Load(owner, "Store.dll");
        Bind(image, "Access", "Set")(1);
        if (Bind(image, "Access", "Nested")(n) == (n ^ 19)) mask |= 2;
        if (Bind(store, "Ledger", "State")(n) == (n ^ 10011)) mask |= 4;
        owner.Unload();
        if (before != null && ReferenceEquals(before, Fault(held))) mask |= 8;
        return n ^ mask;
    }

    public static int Drop(int n)
    {
        held = null;
        return n ^ (Drain() == 0 ? 1 : 0);
    }

    public static int Collect(int n)
    {
        var owner = new AssemblyLoadContext("equal", true);
        Load(owner, "Store.dll");
        var read = Bind(Load(owner, "Access.dll"), "Access", "Collect");
        var value = read(n);
        owner.Unload();
        return value;
    }

    private static void Row(Func<int, int> method)
    {
        int[] args = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine($"PrivateTypes\t{method.Method.Name}\t{string.Join('\t', Array.ConvertAll(args, method.Invoke))}");
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Row(Isolated);
        Row(Cached);
        Row(Transitive);
        Row(Save);
        Row(Reload);
        Row(Drop);
        Row(Isolated);
        Row(Collect);
    }
}
