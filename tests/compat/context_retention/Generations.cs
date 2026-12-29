using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

public static class Generations
{
    private const string Id = "Catalog, Version=2.0.0.0, Culture=neutral, PublicKeyToken=null";
    private const string ClientId = "Referenced, Version=1.0.0.0, Culture=neutral, PublicKeyToken=null";
    private static int calls;
    private static int resolves;
    private static int finalized;
    private static int invalid;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Count()
    {
        int count = 0;
        foreach (var entry in AppDomain.CurrentDomain.GetAssemblies())
            if (entry.FullName == Id || entry.FullName == ClientId) ++count;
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

    private static int Start()
    {
        int before = Drain();
        calls = resolves = finalized = invalid = 0;
        return before;
    }

    private static Assembly LoadImage(AssemblyLoadContext owner, string file)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(file)!;
        var image = owner.LoadFromStream(stream);
        stream.Close();
        return image;
    }

    private class Layer : AssemblyLoadContext
    {
        public Layer() : base(true) { }
        public Layer(string? label, bool collectible) : base(label, collectible) { }
        public bool Alternate;

        public void Observe(AssemblyLoadContext sender)
        {
            ++calls;
            if (!IsCollectible || sender.Name != Name || !AssemblyLoadContext.All.Contains(sender)) ++invalid;
            GC.Collect();
            if (!sender.Assemblies.Any()) ++invalid;
        }

        public Assembly? Resolve(AssemblyLoadContext sender, AssemblyName requested)
        {
            ++resolves;
            if (requested.Name != "Catalog" || sender.Name != Name) return null;
            GC.Collect();
            return LoadImage(sender, Alternate ? "Replacement.dll" : "Catalog.dll");
        }
    }

    private class Middle : Layer
    {
        public Middle() { }
        public Middle(string? label, bool collectible) : base(label, collectible) { }
    }

    private sealed class Leaf : Middle { }
    private sealed class NamedLeaf : Middle
    {
        public NamedLeaf(string? label, bool collectible = true) : base(label, collectible) { }
    }
    private sealed class FinalLeaf : Middle
    {
        ~FinalLeaf() { ++finalized; }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Retire(Layer owner, string? label, bool unload)
    {
        owner.Unloading += owner.Observe;
        var loaded = LoadImage(owner, "Catalog.dll");
        var alias = AssemblyLoadContext.GetLoadContext(loaded)!;
        if (alias.Name != label || owner.Name != label || !alias.IsCollectible) ++invalid;
        if (unload)
        {
            alias.Unload();
            owner.Unload();
        }
        return new WeakReference(owner);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Plain(bool explicitUnload) => Retire(new Leaf(), null, explicitUnload);
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Named(bool explicitUnload) => Retire(new NamedLeaf("generation"), "generation", explicitUnload);
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Final(bool explicitUnload) => Retire(new FinalLeaf(), null, explicitUnload);

    private static int Check(int input, int before, WeakReference weak, int expectedFinalizers)
    {
        int flags = Drain() == before ? 1 : 0;
        if (!weak.IsAlive) flags |= 2;
        if (calls == 1 && invalid == 0) flags |= 4;
        if (finalized == expectedFinalizers) flags |= 8;
        return input ^ flags;
    }

    public static int PlainImplicit(int x) => Check(x, Start(), Plain(false), 0);
    public static int PlainExplicit(int x) => Check(x, Start(), Plain(true), 0);
    public static int NamedImplicit(int x) => Check(x, Start(), Named(false), 0);
    public static int NamedExplicit(int x) => Check(x, Start(), Named(true), 0);
    public static int FinalImplicit(int x) => Check(x, Start(), Final(false), 1);
    public static int FinalExplicit(int x) => Check(x, Start(), Final(true), 0);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Describe(AssemblyLoadContext owner)
    {
        var image = LoadImage(owner, "Catalog.dll");
        owner.Unloading += new Action<AssemblyLoadContext>(Notify);
        int flags = owner.ToString().Contains("Generations+Leaf") ? 1 : 0;
        if (AssemblyLoadContext.GetLoadContext(image) == owner && owner.Name == null) flags |= 2;
        return flags;
    }

    private static void Notify(AssemblyLoadContext sender)
    {
        if (sender.IsCollectible) ++calls;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Display() => Describe(new Leaf());

    public static int DerivedName(int x)
    {
        int before = Start();
        int flags = Display();
        if (Drain() == before) flags |= 4;
        if (calls == 1) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Membership()
    {
        var current = new Leaf();
        LoadImage(current, "Catalog.dll");
        current.Unloading += current.Observe;
        int flags = AssemblyLoadContext.All.Contains(current) ? 1 : 0;
        current.Unload();
        if (!AssemblyLoadContext.All.Contains(current)) flags |= 2;
        return flags;
    }

    public static int DerivedContains(int x)
    {
        int before = Start();
        int flags = Membership();
        if (Drain() == before) flags |= 4;
        if (calls == 1 && invalid == 0) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ConstructBoth()
    {
        // The same MemberRef is used by newobj here and call in Layer's constructor.
        var direct = new AssemblyLoadContext("same", true);
        var derived = new NamedLeaf("same");
        var first = LoadImage(direct, "Catalog.dll");
        var second = LoadImage(derived, "Replacement.dll");
        direct.Unloading += new Action<AssemblyLoadContext>(Notify);
        derived.Unloading += derived.Observe;
        int flags = first != second && direct.Name == derived.Name ? 1 : 0;
        direct.Unload();
        if (!AssemblyLoadContext.All.Contains(direct) && AssemblyLoadContext.All.Contains(derived) &&
            derived.Assemblies.Contains(second)) flags |= 2;
        return flags;
    }

    public static int SharedToken(int x)
    {
        int before = Start();
        int flags = ConstructBoth();
        if (Drain() == before) flags |= 4;
        if (calls == 2 && invalid == 0) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference NonCollectible()
    {
        var owner = new NamedLeaf(null, false);
        if (owner.IsCollectible || owner.Name != null) ++invalid;
        try { owner.Unload(); }
        catch (InvalidOperationException) { ++calls; }
        if (!AssemblyLoadContext.All.Contains(owner)) ++invalid;
        return new WeakReference(owner);
    }

    public static int Permanent(int x)
    {
        int before = Start();
        int count = AssemblyLoadContext.All.Count();
        var weak = NonCollectible();
        int flags = Drain() == before ? 1 : 0;
        if (weak.IsAlive) flags |= 2;
        if (AssemblyLoadContext.All.Count() == count + 1) flags |= 4;
        if (calls == 1 && invalid == 0) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Assembly ResolveReference(Layer owner, bool replacement)
    {
        owner.Alternate = replacement;
        owner.Unloading += owner.Observe;
        owner.Resolving += owner.Resolve;
        var client = LoadImage(owner, "Referenced.dll");
        if (client.FullName != ClientId) ++invalid;
        foreach (var name in client.GetReferencedAssemblies())
        {
            if (name.Name != "Catalog") continue;
            var target = owner.LoadFromAssemblyName(name);
            var alias = AssemblyLoadContext.GetLoadContext(target)!;
            if (target.FullName != Id || alias.LoadFromAssemblyName(name) != target ||
                alias.Assemblies.Count() != 2 || !alias.Assemblies.Contains(client)) ++invalid;
            return target;
        }
        throw new InvalidOperationException();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Assembly Retiring(Layer owner, bool unload)
    {
        var image = ResolveReference(owner, false);
        if (unload) owner.Unload();
        return image;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Reload(Assembly old, Layer next, int before)
    {
        int flags = Drain() == before + 2 && calls == 1 ? 1 : 0;
        var previous = AssemblyLoadContext.GetLoadContext(old)!;
        var replacement = ResolveReference(next, true);
        var current = AssemblyLoadContext.GetLoadContext(replacement)!;
        if (previous != current && previous.Name == current.Name &&
            !AssemblyLoadContext.All.Contains(previous) && AssemblyLoadContext.All.Contains(current) &&
            old != replacement && previous.Assemblies.Count() == 2 && current.Assemblies.Count() == 2 &&
            previous.LoadFromAssemblyName(new AssemblyName(Id)) == old &&
            current.LoadFromAssemblyName(new AssemblyName(Id)) == replacement &&
            old.GetManifestResourceStream("Neutral.bin")!.ReadByte() == 'O' &&
            replacement.GetManifestResourceStream("Neutral.bin")!.ReadByte() == 'R') flags |= 2;
        try { LoadImage(previous, "Replacement.dll"); }
        catch (InvalidOperationException) { return flags; }
        return 0;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Assembly OldGeneration(bool unload) => Retiring(new Leaf(), unload);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Assembly OldNamedGeneration(bool unload) => Retiring(new NamedLeaf("same"), unload);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Pair(int before, bool explicitUnload)
    {
        var saved = OldGeneration(explicitUnload);
        return Reload(saved, new Leaf(), before);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int NamedPair(int before, bool explicitUnload)
    {
        var saved = OldNamedGeneration(explicitUnload);
        return Reload(saved, new NamedLeaf("same"), before);
    }

    private static int Finish(int x, int before, int flags)
    {
        if (Drain() == before) flags |= 4;
        if (calls == 2 && resolves == 2 && invalid == 0) flags |= 8;
        return x ^ flags;
    }

    public static int ReloadImplicit(int x)
    {
        int before = Start();
        return Finish(x, before, Pair(before, false));
    }

    public static int ReloadExplicit(int x)
    {
        int before = Start();
        return Finish(x, before, Pair(before, true));
    }

    public static int NamedReloadImplicit(int x)
    {
        int before = Start();
        return Finish(x, before, NamedPair(before, false));
    }

    public static int NamedReloadExplicit(int x)
    {
        int before = Start();
        return Finish(x, before, NamedPair(before, true));
    }

    private static void Write(string name, Func<int, int> method)
    {
        Console.Write("Generations\t" + name);
        foreach (int input in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + method(input));
        Console.WriteLine();
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Write(nameof(PlainImplicit), PlainImplicit);
        Write(nameof(PlainExplicit), PlainExplicit);
        Write(nameof(NamedImplicit), NamedImplicit);
        Write(nameof(NamedExplicit), NamedExplicit);
        Write(nameof(FinalImplicit), FinalImplicit);
        Write(nameof(FinalExplicit), FinalExplicit);
        Write(nameof(DerivedName), DerivedName);
        Write(nameof(DerivedContains), DerivedContains);
        Write(nameof(SharedToken), SharedToken);
        Write(nameof(Permanent), Permanent);
        Write(nameof(ReloadImplicit), ReloadImplicit);
        Write(nameof(ReloadExplicit), ReloadExplicit);
        Write(nameof(NamedReloadImplicit), NamedReloadImplicit);
        Write(nameof(NamedReloadExplicit), NamedReloadExplicit);
    }
}
