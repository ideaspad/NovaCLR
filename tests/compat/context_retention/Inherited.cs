using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

public static class Inherited
{
    private const string Identity = "Catalog, Version=2.0.0.0, Culture=neutral, PublicKeyToken=null";
    private static int calls;
    private static int invalid;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Count()
    {
        int count = 0;
        foreach (var entry in AppDomain.CurrentDomain.GetAssemblies())
            if (entry.FullName == Identity) ++count;
        return count;
    }

    private static int Drain()
    {
        // First permit finalization of the context, then release its loader.
        for (int i = 0; i < 4; ++i)
        {
            GC.Collect();
            GC.WaitForPendingFinalizers();
        }
        return Count();
    }

    private sealed class Owner : AssemblyLoadContext
    {
        public Owner() : base(true) { }

        public void Record(AssemblyLoadContext sender)
        {
            ++calls;
            if (!IsCollectible || !sender.IsCollectible ||
                !AssemblyLoadContext.All.Contains(sender)) ++invalid;
            GC.Collect();
            if (!IsCollectible || sender.Assemblies.Count() != 1) ++invalid;
        }

        public Assembly? Resolve(object? source, ResolveEventArgs args)
        {
            AppDomain.CurrentDomain.ResourceResolve -= Resolve;
            if (IsCollectible) ++releases;
            return null;
        }
    }

    private static int releases;
    private static int finalized;

    private sealed class DeclaredOwner : AssemblyLoadContext
    {
        public DeclaredOwner() : base(true) { }
        ~DeclaredOwner() { ++finalized; }
        public void Observe(AssemblyLoadContext sender)
        {
            ++calls;
            if (!IsCollectible || sender.Assemblies.Count() != 1) ++invalid;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference DropDeclared(bool unload)
    {
        var owner = new DeclaredOwner();
        Populate(owner);
        owner.Unloading += owner.Observe;
        if (unload) owner.Unload();
        return new WeakReference(owner);
    }

    private static void Populate(AssemblyLoadContext owner)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("Catalog.dll")!;
        if (owner.LoadFromStream(stream).FullName != Identity) ++invalid;
        stream.Close();
    }

    private static Owner Create()
    {
        var owner = new Owner();
        Populate(owner);
        owner.Unloading += owner.Record;
        return owner;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Drop(int mode)
    {
        var owner = Create();
        if (mode == 1)
        {
            var peer = Create();
            owner.Unloading += peer.Record;
            peer.Unloading += owner.Record;
        }
        if (mode == 5) AppDomain.CurrentDomain.ResourceResolve += owner.Resolve;
        if (mode == 6)
        {
            owner.Unload();
            owner.Unload();
        }
        if (mode == 8)
        {
            GC.SuppressFinalize(owner);
            GC.ReRegisterForFinalize(owner);
        }
        if (mode == 11)
        {
            var alias = AssemblyLoadContext.GetLoadContext(owner.Assemblies.ToArray()[0])!;
            alias.Unload();
            alias.Unload();
        }
        return new WeakReference(owner);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Assembly[] SaveImage() => Create().Assemblies.ToArray();

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static IEnumerable<Assembly> SaveQuery() => Create().Assemblies;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static AssemblyLoadContext[] SaveSnapshot()
    {
        var owner = Create();
        var list = AssemblyLoadContext.All.ToArray();
        if (owner.Assemblies.Count() != 1) ++invalid;
        return list;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Hold(int mode, int before, int contexts)
    {
        if (mode == 2)
        {
            var image = SaveImage();
            int flags = Drain() == before + 1 && calls == 1 ? 1 : 0;
            var owner = AssemblyLoadContext.GetLoadContext(image[0])!;
            if (image[0].FullName == Identity && !AssemblyLoadContext.All.Contains(owner) &&
                owner.Assemblies.Contains(image[0])) flags |= 2;
            return flags;
        }
        if (mode == 3)
        {
            var snapshot = SaveSnapshot();
            int flags = Drain() == before + 1 && calls == 0 ? 1 : 0;
            foreach (var item in snapshot)
                if (item.IsCollectible && item.Assemblies.Count() == 1) flags |= 2;
            return flags;
        }
        if (mode == 4)
        {
            var query = SaveQuery();
            int flags = Drain() == before + 1 && calls == 0 ? 1 : 0;
            if (query.Count() == 1 && query.ToArray()[0].FullName == Identity) flags |= 2;
            return flags;
        }
        if (mode == 7)
        {
            var peer = Create();
            var weak = Drop(0);
            int flags = Drain() == before + 1 && calls == 1 && !weak.IsAlive ? 1 : 0;
            if (peer.Assemblies.Count() == 1 && AssemblyLoadContext.All.Count() == contexts + 1) flags |= 2;
            return flags;
        }
        var saved = mode == 9 || mode == 10 ? DropDeclared(mode == 10) : Drop(mode);
        if (mode == 5)
        {
            int flags = Drain() == before + 1 && calls == 0 && saved.IsAlive ? 1 : 0;
            if (Assembly.GetExecutingAssembly().GetManifestResourceStream("missing.bin") == null &&
                releases == 1) flags |= 2;
            return flags;
        }
        int result = Drain() == before && !saved.IsAlive ? 1 : 0;
        if (calls == (mode == 1 ? 4 : 1)) result |= 2;
        return result;
    }

    private static int Probe(int input, int mode, IEnumerable<AssemblyLoadContext> live)
    {
        int before = Drain();
        int contexts = live.Count();
        calls = invalid = releases = finalized = 0;
        int flags = Hold(mode, before, contexts);
        int expected = mode == 1 ? 4 : mode == 7 ? 2 : 1;
        if (Drain() == before && live.Count() == contexts) flags |= 4;
        if (calls == expected && invalid == 0 && finalized == (mode == 9 ? 1 : 0)) flags |= 8;
        return input ^ flags;
    }

    public static int SelfCycle(int x) => Probe(x, 0, AssemblyLoadContext.All);
    public static int PeerCycle(int x) => Probe(x, 1, AssemblyLoadContext.All);
    public static int HeldAssembly(int x) => Probe(x, 2, AssemblyLoadContext.All);
    public static int HeldSnapshot(int x) => Probe(x, 3, AssemblyLoadContext.All);
    public static int HeldQuery(int x) => Probe(x, 4, AssemblyLoadContext.All);
    public static int HeldListener(int x) => Probe(x, 5, AssemblyLoadContext.All);
    public static int Explicit(int x) => Probe(x, 6, AssemblyLoadContext.All);
    public static int Mixed(int x) => Probe(x, 7, AssemblyLoadContext.All);
    public static int ReRegistered(int x) => Probe(x, 8, AssemblyLoadContext.All);
    public static int Declared(int x) => Probe(x, 9, AssemblyLoadContext.All);
    public static int DeclaredExplicit(int x) => Probe(x, 10, AssemblyLoadContext.All);
    public static int Alias(int x) => Probe(x, 11, AssemblyLoadContext.All);

    private static void Write(string name, Func<int, int> method)
    {
        Console.Write("Inherited\t" + name);
        foreach (int input in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + method(input));
        Console.WriteLine();
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Write(nameof(SelfCycle), SelfCycle);
        Write(nameof(PeerCycle), PeerCycle);
        Write(nameof(HeldAssembly), HeldAssembly);
        Write(nameof(HeldSnapshot), HeldSnapshot);
        Write(nameof(HeldQuery), HeldQuery);
        Write(nameof(HeldListener), HeldListener);
        Write(nameof(Explicit), Explicit);
        Write(nameof(Mixed), Mixed);
        Write(nameof(ReRegistered), ReRegistered);
        Write(nameof(Declared), Declared);
        Write(nameof(DeclaredExplicit), DeclaredExplicit);
        Write(nameof(Alias), Alias);
    }
}
