using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

public static class Registered
{
    private const string Catalog = "Catalog, Version=2.0.0.0, Culture=neutral, PublicKeyToken=null";
    private const string Client = "Referenced, Version=1.0.0.0, Culture=neutral, PublicKeyToken=null";
    private static int calls;
    private static int invalid;

    private class Base : AssemblyLoadContext
    {
        public Base(string name) : base(name, true) { }
    }

    private sealed class Isolated : Base
    {
        public Isolated() : base("private") { }
        public void Notify(AssemblyLoadContext sender)
        {
            ++calls;
            if (sender.Name != Name || sender.Assemblies.Count() != 2) ++invalid;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Count()
    {
        int count = 0;
        foreach (var assembly in AppDomain.CurrentDomain.GetAssemblies())
            if (assembly.FullName == Catalog || assembly.FullName == Client) ++count;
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

    private static Assembly Load(AssemblyLoadContext owner, string file)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(file)!;
        var image = owner.LoadFromStream(stream);
        stream.Close();
        return image;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Assembly Private(bool replacement, bool unload)
    {
        var owner = new Isolated();
        owner.Unloading += owner.Notify;
        var target = Load(owner, replacement ? "Replacement.dll" : "Catalog.dll");
        var client = Load(owner, "Referenced.dll");
        int matched = 0;
        foreach (var reference in client.GetReferencedAssemblies())
        {
            if (reference.Name != "Catalog") continue;
            if (owner.LoadFromAssemblyName(reference) == target) ++matched;
        }
        if (matched != 1 || client.FullName != Client || target.FullName != Catalog) ++invalid;
        if (unload) owner.Unload();
        return target;
    }

    private static int First(Assembly image)
    {
        var stream = image.GetManifestResourceStream("Neutral.bin")!;
        int result = stream.ReadByte();
        stream.Close();
        return result;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Compare(int x, Assembly shared, bool unload)
    {
        var old = Private(false, unload);
        int flags = Drain() == 4 && calls == 1 ? 1 : 0;
        int mid = Loaded.Referenced.Invoke(x);
        var next = Private(true, !unload);
        if (Drain() == 6 && calls == 2 &&
            old != next && old != shared && next != shared &&
            First(old) == 'O' && First(next) == 'R' &&
            AssemblyLoadContext.GetLoadContext(old) != AssemblyLoadContext.GetLoadContext(next) &&
            mid == Loaded.Referenced.Invoke(x)) flags |= 2;
        return flags;
    }

    private static int Probe(int x, bool unload)
    {
        // Static calls execute the registered definitions. Private streams
        // with identical metadata identities are only queried in this test.
        int first = Loaded.Referenced.Invoke(x);
        var host = AssemblyLoadContext.Default;
        var shared = host.LoadFromAssemblyName(new AssemblyName(Catalog));
        var client = host.LoadFromAssemblyName(new AssemblyName(Client));
        if (Drain() != 2) return 0;
        calls = invalid = 0;
        int flags = Compare(x, shared, unload);
        if (Drain() == 2 && calls == 2 && invalid == 0 &&
            host.LoadFromAssemblyName(new AssemblyName(Catalog)) == shared &&
            host.LoadFromAssemblyName(new AssemblyName(Client)) == client) flags |= 4;
        int last = Loaded.Referenced.Invoke(x);
        if (first == last && last == Loaded.Catalog.Read(x) &&
            AssemblyLoadContext.GetLoadContext(shared) == host &&
            AssemblyLoadContext.GetLoadContext(client) == host) flags |= 8;
        return last ^ flags;
    }

    public static int ExplicitFirst(int x) => Probe(x, true);
    public static int ImplicitFirst(int x) => Probe(x, false);

    private static void Write(string name, Func<int, int> method)
    {
        Console.Write("Registered\t" + name);
        foreach (int input in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + method(input));
        Console.WriteLine();
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Write(nameof(ExplicitFirst), ExplicitFirst);
        Write(nameof(ImplicitFirst), ImplicitFirst);
    }
}
