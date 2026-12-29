using System;
using System.IO;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

public static class VersionLoader
{
    private static Func<int, int> held;

    private static Assembly Read(AssemblyLoadContext owner, string name)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(name);
        var image = owner.LoadFromStream(stream);
        stream.Close();
        return image;
    }

    private static Func<int, int> Bind(Assembly image, string method) =>
        (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), image.GetType("Relay", true), method);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Active()
    {
        int count = 0;
        foreach (var image in AppDomain.CurrentDomain.GetAssemblies())
            if (image.IsCollectible && image.GetName().Name == "VersionLeaf") ++count;
        return count;
    }

    private static int Drain()
    {
        for (int i = 0; i < 4; ++i)
        {
            GC.Collect();
            GC.WaitForPendingFinalizers();
        }
        return Active();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Pair(int n, bool reverse)
    {
        var a = new AssemblyLoadContext("same", true);
        var b = new AssemblyLoadContext("same", true);
        var left = Bind(Read(a, "Relay.dll"), "Run");
        var right = Bind(Read(b, "Relay.dll"), "Run");
        Read(b, reverse ? "Old.dll" : "New.dll");
        Read(a, reverse ? "New.dll" : "Old.dll");
        int x = reverse ? 73 : 19;
        int y = reverse ? 19 : 73;
        int mask = right(n) == (n ^ y) ? 1 : 0;
        if (left(n) == (n ^ x)) mask |= 2;
        a.Unload();
        b.Unload();
        if (Drain() == 2 && left(n) == (n ^ x) && right(n) == (n ^ y)) mask |= 4;
        return mask;
    }

    public static int Isolated(int n)
    {
        int mask = Pair(n, false);
        if (Drain() == 0) mask |= 8;
        if (Pair(n, true) == 7 && Drain() == 0) mask |= 16;
        return n ^ mask;
    }

    public static int Exact(int n)
    {
        var a = new AssemblyLoadContext("same", true);
        var b = new AssemblyLoadContext("same", true);
        Read(a, "New.dll");
        Read(b, "Old.dll");
        var left = Bind(Read(a, "Strict.dll"), "Run");
        var right = Bind(Read(b, "Relay.dll"), "Run");
        int mask = left(n) == (n ^ 73) && right(n) == (n ^ 19) ? 1 : 0;
        try { Read(b, "New.dll"); }
        catch (FileLoadException) { mask |= 2; }
        if (right(n) == (n ^ 19)) mask |= 4;
        a.Unload();
        b.Unload();
        return n ^ mask;
    }

    public static int Lower(int n)
    {
        var a = new AssemblyLoadContext("same", true);
        var b = new AssemblyLoadContext("same", true);
        var wrong = Bind(Read(a, "Strict.dll"), "Run");
        var valid = Bind(Read(b, "Strict.dll"), "Run");
        Read(a, "Old.dll");
        Read(b, "New.dll");
        int mask = 0;
        try { wrong(n); }
        catch (FileNotFoundException) { mask |= 1; }
        if (valid(n) == (n ^ 73)) mask |= 2;
        try { wrong(n); }
        catch (FileNotFoundException) { mask |= 4; }
        a.Unload();
        b.Unload();
        return n ^ mask;
    }

    public static int Retry(int n)
    {
        var a = new AssemblyLoadContext("same", true);
        var b = new AssemblyLoadContext("same", true);
        var relay = Read(a, "Relay.dll");
        var entry = Bind(relay, "Run");
        var peer = Bind(Read(b, "Relay.dll"), "Run");
        int mask = 0;
        try { entry(n); }
        catch (FileNotFoundException) { mask |= 1; }
        Read(a, "New.dll");
        Read(b, "New.dll");
        Read(a, "Middle.dll");
        // A miss belongs to this requested identity in this loader. A
        // newly admitted caller of the same version sees the same miss.
        try { Bind(relay, "Chain")(n); }
        catch (FileNotFoundException) { mask |= 2; }
        if (Bind(Read(a, "Strict.dll"), "Run")(n) == (n ^ 73)) mask |= 4;
        if (peer(n) == (n ^ 73)) mask |= 8;
        a.Unload();
        b.Unload();
        try { entry(n); }
        catch (FileNotFoundException) { mask |= 16; }
        return n ^ mask;
    }

    public static int ExactRetry(int n)
    {
        var a = new AssemblyLoadContext("same", true);
        var entry = Bind(Read(a, "Relay.dll"), "Run");
        int mask = 0;
        try { entry(n); }
        catch (FileNotFoundException) { mask |= 1; }
        Read(a, "Old.dll");
        if (entry(n) == (n ^ 19)) mask |= 2;
        a.Unload();
        if (entry(n) == (n ^ 19)) mask |= 4;
        return n ^ mask;
    }

    public static int Metadata(int n)
    {
        var a = new AssemblyLoadContext("same", true);
        var b = new AssemblyLoadContext("same", true);
        var relay = Read(a, "Relay.dll");
        int mask = relay.GetType("Tag") == null ? 1 : 0;
        Read(a, "New.dll");
        try { Bind(relay, "Run")(n); }
        catch (FileNotFoundException) { mask |= 2; }
        var peer = Read(b, "Relay.dll");
        try { Bind(peer, "Run")(n); }
        catch (FileNotFoundException) { mask |= 4; }
        Read(b, "New.dll");
        if (Read(b, "Middle.dll").GetType("Tag") == null) mask |= 8;
        a.Unload();
        b.Unload();
        return n ^ mask;
    }

    public static int Save(int n)
    {
        held = null;
        int mask = Drain() == 0 ? 1 : 0;
        var owner = new AssemblyLoadContext("same", true);
        held = Bind(Read(owner, "Relay.dll"), "Chain");
        Read(owner, "Middle.dll");
        Read(owner, "New.dll");
        if (held(n) == (n ^ 77)) mask |= 2;
        owner.Unload();
        return n ^ mask;
    }

    public static int Recall(int n)
    {
        int mask = Drain() == 1 ? 1 : 0;
        var fresh = new AssemblyLoadContext("same", true);
        Read(fresh, "Old.dll");
        Read(fresh, "Middle.dll");
        var entry = Bind(Read(fresh, "Relay.dll"), "Chain");
        if (entry(n) == (n ^ 23)) mask |= 2;
        fresh.Unload();
        if (held(n) == (n ^ 77)) mask |= 4;
        return n ^ mask;
    }

    public static int Drop(int n)
    {
        held = null;
        return n ^ (Drain() == 0 ? 1 : 0);
    }

    private static void Row(Func<int, int> method)
    {
        int[] args = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine($"VersionLoader\t{method.Method.Name}\t{string.Join('\t', Array.ConvertAll(args, method.Invoke))}");
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Row(Exact);
        Row(Isolated);
        Row(Lower);
        Row(Retry);
        Row(ExactRetry);
        Row(Metadata);
        Row(Save);
        Row(Recall);
        Row(Drop);
    }
}
