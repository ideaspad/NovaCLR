using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

public static class Implicit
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

    private static void Observe(AssemblyLoadContext owner)
    {
        ++calls;
        if (owner.Name != "same" || !owner.IsCollectible || !AssemblyLoadContext.All.Contains(owner)) ++invalid;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Populate(AssemblyLoadContext owner, bool listen)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("Catalog.dll")!;
        if (owner.LoadFromStream(stream).FullName != Identity) ++invalid;
        stream.Close();
        if (listen) owner.Unloading += new Action<AssemblyLoadContext>(Observe);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Drop(bool listen, bool unload)
    {
        var owner = new AssemblyLoadContext("same", true);
        Populate(owner, listen);
        if (unload)
        {
            owner.Unload();
            owner.Unload();
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Assembly[] SaveImage()
    {
        var owner = new AssemblyLoadContext("same", true);
        Populate(owner, true);
        return owner.Assemblies.ToArray();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static AssemblyName[] SaveName() => SaveImage()[0].GetReferencedAssemblies();

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static AssemblyLoadContext[] SaveContexts()
    {
        var owner = new AssemblyLoadContext("same", true);
        Populate(owner, true);
        var snapshot = AssemblyLoadContext.All.ToArray();
        int matches = 0;
        foreach (var item in snapshot)
            if (item == owner) ++matches;
        if (matches != 1) ++invalid;
        return snapshot;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Hold(int mode, int before)
    {
        if (mode == 0)
        {
            var saved = SaveName();
            int flags = Drain() == before && calls == 1 ? 1 : 0;
            for (int i = 0; i < saved.Length; ++i)
                if (saved[i].Name == "System.Runtime") flags |= 2;
            return flags;
        }
        if (mode == 1)
        {
            var saved = SaveImage();
            int flags = Drain() == before + 1 ? 1 : 0;
            var owner = AssemblyLoadContext.GetLoadContext(saved[0])!;
            if (calls == 1 && saved.Length == 1 && saved[0].FullName == Identity &&
                owner.Name == "same" && !AssemblyLoadContext.All.Contains(owner) &&
                owner.Assemblies.Contains(saved[0])) flags |= 2;
            owner.Unload();
            owner.Unload();
            return flags;
        }
        if (mode == 2)
        {
            var saved = SaveContexts();
            int flags = Drain() == before + 1 && calls == 0 ? 1 : 0;
            for (int i = 0; i < saved.Length; ++i)
                if (saved[i].Name == "same" && saved[i].Assemblies.Count() == 1) flags |= 2;
            return flags;
        }
        var peer = new AssemblyLoadContext("same", true);
        Populate(peer, true);
        Drop(true, mode == 4);
        int result = Drain() == before + 1 && calls == 1 ? 1 : 0;
        if (peer.Assemblies.Count() == 1 && AssemblyLoadContext.All.Contains(peer)) result |= 2;
        peer.Unload();
        peer.Unload();
        return result;
    }

    private static int Probe(int input, int mode, IEnumerable<AssemblyLoadContext> live)
    {
        int before = Drain();
        int contexts = live.Count();
        calls = 0;
        invalid = 0;
        int flags = 0;
        if (mode < 5)
        {
            flags = Hold(mode, before);
        }
        else
        {
            Drop(mode != 5, mode == 7);
            if (Drain() == before) flags |= 1;
            if (live.Count() == contexts) flags |= 2;
        }
        int expected = mode == 5 ? 0 : mode == 3 || mode == 4 ? 2 : 1;
        if (Drain() == before && live.Count() == contexts) flags |= 4;
        if (calls == expected && invalid == 0) flags |= 8;
        return input ^ flags;
    }

    public static int DetachedName(int x) => Probe(x, 0, AssemblyLoadContext.All);
    public static int SavedAssembly(int x) => Probe(x, 1, AssemblyLoadContext.All);
    public static int SavedContexts(int x) => Probe(x, 2, AssemblyLoadContext.All);
    public static int ImplicitPeer(int x) => Probe(x, 3, AssemblyLoadContext.All);
    public static int ExplicitPeer(int x) => Probe(x, 4, AssemblyLoadContext.All);
    public static int Unobserved(int x) => Probe(x, 5, AssemblyLoadContext.All);
    public static int Observed(int x) => Probe(x, 6, AssemblyLoadContext.All);
    public static int Twice(int x) => Probe(x, 7, AssemblyLoadContext.All);

    private static void Write(string name, Func<int, int> method)
    {
        Console.Write("Implicit\t" + name);
        foreach (int input in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + method(input));
        Console.WriteLine();
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Write(nameof(DetachedName), DetachedName);
        Write(nameof(SavedAssembly), SavedAssembly);
        Write(nameof(SavedContexts), SavedContexts);
        Write(nameof(ImplicitPeer), ImplicitPeer);
        Write(nameof(ExplicitPeer), ExplicitPeer);
        Write(nameof(Unobserved), Unobserved);
        Write(nameof(Observed), Observed);
        Write(nameof(Twice), Twice);
    }
}
