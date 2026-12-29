using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

public static class Overrides
{
    private const string Id = "Catalog, Version=2.0.0.0, Culture=neutral, PublicKeyToken=null";
    private const string Client = "Referenced, Version=1.0.0.0, Culture=neutral, PublicKeyToken=null";
    private static int attempts;
    private static int fallbacks;
    private static int unloads;
    private static int invalid;
    private static Root? saved;

    private static Assembly Read(AssemblyLoadContext owner, string file)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(file)!;
        var image = owner.LoadFromStream(stream);
        stream.Close();
        return image;
    }

    private class LoaderBase : AssemblyLoadContext
    {
        public LoaderBase() : base("override", true) { }
    }

    private class Root : LoaderBase
    {
        public int Mode;

        protected override Assembly? Load(AssemblyName request)
        {
            ++attempts;
            if (request.Name != "Catalog" || Name != "override" || !IsCollectible) ++invalid;
            GC.Collect();
            if (Mode == 1) return base.Load(request);
            if (Mode == 2) throw new InvalidOperationException();
            if (Mode == 3) return Assembly.GetExecutingAssembly();
            if (Mode == 4) return null;
            return Read(this, "Catalog.dll");
        }

        public Assembly? Rescue(AssemblyLoadContext sender, AssemblyName name)
        {
            ++fallbacks;
            if (name.Name != "Catalog" || Mode != 1 || attempts != 1) ++invalid;
            return Read(sender, "Replacement.dll");
        }

        public void Retire(AssemblyLoadContext sender)
        {
            ++unloads;
            if (sender.Name != "override" || sender.Assemblies.Count() != 2) ++invalid;
        }

        public void Inspect(Assembly image)
        {
            if (image.FullName != Client) ++invalid;
        }
    }

    // A valid, uninstantiated sibling. A loader probe must not force
    // verification of the unrelated TypedReference body.
    private sealed class Dormant : Root
    {
        protected override Assembly? Load(AssemblyName request)
        {
            TypedReference reference = __makeref(request);
            return base.Load(__refvalue(reference, AssemblyName));
        }
    }

    private class Mid : Root { }
    private sealed class Leaf : Mid { }
    private sealed class Specialized : Mid
    {
        protected override Assembly? Load(AssemblyName request)
        {
            ++attempts;
            if (request.Name != "Catalog") ++invalid;
            return Read(this, "Replacement.dll");
        }
    }

    private class Shadow : Mid
    {
        protected new virtual Assembly? Load(AssemblyName request)
        {
            ++invalid;
            return null;
        }
    }

    private sealed class Hidden : Shadow
    {
        protected override Assembly? Load(AssemblyName request)
        {
            ++invalid;
            return null;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Count()
    {
        int n = 0;
        foreach (var image in AppDomain.CurrentDomain.GetAssemblies())
            if (image.FullName == Id || image.FullName == Client) ++n;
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

    private static int Confirm(AssemblyLoadContext owner, AssemblyName name, Assembly selected, int marker)
    {
        if (selected.FullName != Id || AssemblyLoadContext.GetLoadContext(selected) != owner) ++invalid;
        if (owner.LoadFromAssemblyName(name) != selected || owner.Assemblies.Count() != 2) ++invalid;
        var stream = selected.GetManifestResourceStream("Neutral.bin")!;
        int first = stream.ReadByte();
        stream.Close();
        return first == marker ? 1 : 0;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Probe(Root owner, int mode)
    {
        owner.Mode = mode;
        var client = Read(owner, "Referenced.dll");
        owner.Inspect(client);
        owner.Unloading += owner.Retire;
        if (mode != 4) owner.Resolving += owner.Rescue;
        foreach (var request in client.GetReferencedAssemblies())
        {
            if (request.Name != "Catalog") continue;
            int flags = 0;
            try
            {
                if (mode == 5)
                {
                    var scope = owner.EnterContextualReflection();
                    try { flags = Confirm(owner, request, Assembly.Load(request), 'O'); }
                    finally { scope.Dispose(); }
                }
                else if (mode == 6)
                {
                    var scope = owner.EnterContextualReflection();
                    try { flags = Confirm(owner, request, Assembly.Load(Id), 'O'); }
                    finally { scope.Dispose(); }
                }
                else
                {
                    var actual = owner.LoadFromAssemblyName(request);
                    flags = Confirm(owner, request, actual, mode == 1 || mode == 7 ? 'R' : 'O');
                }
            }
            catch (FileLoadException error)
            {
                if (mode == 2 && error.InnerException is InvalidOperationException || mode == 3) flags = 1;
            }
            catch (FileNotFoundException)
            {
                if (mode == 4) flags = 1;
            }
            if (mode == 2 || mode == 3 || mode == 4)
            {
                if (owner.Assemblies.Count() != 1) ++invalid;
                owner.Mode = 0;
                var value = owner.LoadFromAssemblyName(request);
                if (Confirm(owner, request, value, 'O') != 1) ++invalid;
            }
            if (attempts == (mode == 2 || mode == 3 || mode == 4 ? 2 : 1) &&
                fallbacks == (mode == 1 ? 1 : 0)) flags |= 2;
            return flags;
        }
        return 0;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Create(int mode)
    {
        if (mode == 7) return Probe(new Specialized(), mode);
        if (mode == 8) return Probe(new Hidden(), mode);
        return Probe(new Leaf(), mode);
    }

    private static int Run(int x, int mode)
    {
        int count = Drain();
        attempts = fallbacks = unloads = invalid = 0;
        int flags = Create(mode);
        if (Drain() == count && unloads == 1) flags |= 4;
        if (invalid == 0) flags |= 8;
        return x ^ flags;
    }

    public static int Inherited(int x) => Run(x, 0);
    public static int Fallback(int x) => Run(x, 1);
    public static int ThrowRetry(int x) => Run(x, 2);
    public static int WrongName(int x) => Run(x, 3);
    public static int MissRetry(int x) => Run(x, 4);
    public static int AmbientName(int x) => Run(x, 5);
    public static int AmbientText(int x) => Run(x, 6);
    public static int Nearest(int x) => Run(x, 7);
    public static int HiddenSlot(int x) => Run(x, 8);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void DropSaved()
    {
        var owner = saved;
        saved = null;
        if (owner != null) owner.Unload();
    }

    // These three public entries run in order on the same host context.
    // The probe has no newobj for the loader and must use its retained type.
    public static int SaveOwner(int x)
    {
        DropSaved();
        int flags = Drain() == 0 ? 1 : 0;
        attempts = invalid = 0;
        saved = new Leaf();
        if (Read(saved, "Referenced.dll").FullName == Client) flags |= 2;
        if (saved.IsCollectible) flags |= 4;
        if (saved.Assemblies.Count() == 1) flags |= 8;
        return x ^ flags;
    }

    public static int ProbeSaved(int x)
    {
        GC.Collect();
        var owner = saved;
        if (owner == null) return x;
        var target = owner.LoadFromAssemblyName(new AssemblyName(Id));
        int flags = target.FullName == Id ? 1 : 0;
        if (owner.Assemblies.Count() == 2) flags |= 2;
        if (attempts == 1 && invalid == 0) flags |= 4;
        if (AssemblyLoadContext.GetLoadContext(target)!.Name == "override") flags |= 8;
        return x ^ flags;
    }

    public static int ReleaseSaved(int x)
    {
        DropSaved();
        int flags = Drain() == 0 ? 1 : 0;
        if (saved == null) flags |= 2;
        if (attempts == 1) flags |= 4;
        if (invalid == 0) flags |= 8;
        return x ^ flags;
    }

    public static int BeforeDefault(int x)
    {
        var alternate = Read(AssemblyLoadContext.Default, "Replacement.dll");
        if (alternate.FullName != Id) return x;
        return Run(x, 0);
    }

    private static void Write(string name, Func<int, int> method)
    {
        Console.Write("Overrides\t" + name);
        foreach (int input in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + method(input));
        Console.WriteLine();
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Write(nameof(Inherited), Inherited);
        Write(nameof(Fallback), Fallback);
        Write(nameof(ThrowRetry), ThrowRetry);
        Write(nameof(WrongName), WrongName);
        Write(nameof(MissRetry), MissRetry);
        Write(nameof(AmbientName), AmbientName);
        Write(nameof(AmbientText), AmbientText);
        Write(nameof(Nearest), Nearest);
        Write(nameof(HiddenSlot), HiddenSlot);
        Write(nameof(SaveOwner), SaveOwner);
        Write(nameof(ProbeSaved), ProbeSaved);
        Write(nameof(ReleaseSaved), ReleaseSaved);
        Write(nameof(BeforeDefault), BeforeDefault);
    }
}
