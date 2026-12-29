using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

public static partial class Retention
{
    private const string Identity = "Catalog, Version=2.0.0.0, Culture=neutral, PublicKeyToken=null";
    private static int notifications;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Count()
    {
        int count = 0;
        foreach (var assembly in AppDomain.CurrentDomain.GetAssemblies())
            if (assembly.FullName == Identity) ++count;
        return count;
    }

    private static int Collect()
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
        GC.Collect();
        GC.WaitForPendingFinalizers();
        return Count();
    }

    private static int Finish(int input, int before, int flags)
    {
        if (Collect() == before) flags |= 8;
        return input ^ flags;
    }

    // Neither the temporary load stream nor a returned Assembly may survive
    // on the caller's stack when measuring a context or a deferred query.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Populate(AssemblyLoadContext owner)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("Catalog.dll")!;
        var assembly = owner.LoadFromStream(stream);
        stream.Close();
        return assembly.FullName == Identity;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ObserveBase(int before)
    {
        var owner = new AssemblyLoadContext("base", true);
        int flags = Populate(owner) ? 1 : 0;
        owner.Unload();
        if (Collect() == before) flags |= 2;
        if (owner.IsCollectible && owner.Name == "base" && owner.Assemblies.Count() == 0) flags |= 4;
        return flags;
    }

    public static int BaseOwner(int input)
    {
        int before = Collect();
        return Finish(input, before, ObserveBase(before));
    }

    private sealed class Owner : AssemblyLoadContext
    {
        public Owner() : base(true) {}

        public void Record(AssemblyLoadContext sender) => ++notifications;

        public Owner? Next;
        public bool FailLoad;

        public Assembly? Detach(AssemblyLoadContext sender, AssemblyName name)
        {
            ++notifications;
            sender.Resolving -= Detach;
            sender.Resolving -= Next!.Continue;
            Next = null;
            GC.Collect();
            return null;
        }

        public Assembly? Continue(AssemblyLoadContext sender, AssemblyName name)
        {
            if (IsCollectible && name.Name == "MissingPayload") ++notifications;
            return null;
        }

        public Assembly? DomainDetach(object? sender, ResolveEventArgs args)
        {
            ++notifications;
            AppDomain.CurrentDomain.AssemblyResolve -= DomainDetach;
            AppDomain.CurrentDomain.AssemblyResolve -= Next!.DomainContinue;
            Next = null;
            GC.Collect();
            return null;
        }

        public Assembly? DomainContinue(object? sender, ResolveEventArgs args)
        {
            if (IsCollectible) ++notifications;
            return null;
        }

        public Assembly? ThrowAfterCollection(AssemblyLoadContext sender, AssemblyName name)
        {
            sender.Resolving -= ThrowAfterCollection;
            ++notifications;
            GC.Collect();
            throw new InvalidOperationException();
        }

        public Assembly? OnMissingResource(object? sender, ResolveEventArgs args)
        {
            AppDomain.CurrentDomain.ResourceResolve -= OnMissingResource;
            notifications = notifications * 10 + 2;
            GC.Collect();
            if (IsCollectible) notifications = notifications * 10 + 3;
            return null;
        }

        public void OnLoad(object? sender, AssemblyLoadEventArgs args)
        {
            if (args.LoadedAssembly.FullName != Identity) return;
            AppDomain.CurrentDomain.AssemblyLoad -= OnLoad;
            DispatchLoad(args, false);
        }

        public void OnNestedLoad(object? sender, AssemblyLoadEventArgs args)
        {
            if (args.LoadedAssembly.FullName != Identity) return;
            AppDomain.CurrentDomain.AssemblyLoad -= OnNestedLoad;
            DispatchLoad(args, true);
        }

        public void ThrowOnLoad(object? sender, AssemblyLoadEventArgs args)
        {
            if (args.LoadedAssembly.FullName != Identity) return;
            AppDomain.CurrentDomain.AssemblyLoad -= ThrowOnLoad;
            DispatchLoad(args, false);
            throw new InvalidOperationException();
        }

        public void ThrowOnNestedLoad(object? sender, AssemblyLoadEventArgs args)
        {
            if (args.LoadedAssembly.FullName != Identity) return;
            AppDomain.CurrentDomain.AssemblyLoad -= ThrowOnNestedLoad;
            DispatchLoad(args, true);
            throw new InvalidOperationException();
        }

        private void DispatchLoad(AssemblyLoadEventArgs args, bool nested)
        {
            AppDomain.CurrentDomain.AssemblyLoad -= Next!.AfterLoad;
            Next = null;
            notifications = notifications * 10 + 1;
            if (nested)
            {
                AppDomain.CurrentDomain.ResourceResolve += OnMissingResource;
                if (Assembly.GetExecutingAssembly().GetManifestResourceStream("Missing.bin") != null)
                    return;
            }
            GC.Collect();
            if (args.LoadedAssembly.FullName == Identity) notifications = notifications * 10 + 4;
            if (FailLoad) throw new InvalidOperationException();
        }

        public void AfterLoad(object? sender, AssemblyLoadEventArgs args)
        {
            if (IsCollectible && args.LoadedAssembly.FullName == Identity)
                notifications = notifications * 10 + 5;
        }

        public void SubscribeAgain(AssemblyLoadContext sender)
        {
            ++notifications;
            Unloading += SubscribeAgain;
        }

        public Assembly? ResolveOnce(object? sender, ResolveEventArgs args)
        {
            ++notifications;
            AppDomain.CurrentDomain.ResourceResolve -= ResolveOnce;
            return null;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ObserveDerived(int before)
    {
        var owner = new Owner();
        int flags = Populate(owner) ? 1 : 0;
        owner.Unload();
        if (Collect() == before) flags |= 2;
        if (owner.IsCollectible && owner.Name == null && owner.Assemblies.Count() == 0) flags |= 4;
        return flags;
    }

    public static int DerivedOwner(int input)
    {
        int before = Collect();
        return Finish(input, before, ObserveDerived(before));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ObserveQuery(int before)
    {
        var owner = new AssemblyLoadContext("query", true);
        int flags = Populate(owner) ? 1 : 0;
        var query = owner.Assemblies;
        owner.Unload();
        if (Collect() == before) flags |= 2;
        if (query.Count() == 0 && owner.Name == "query") flags |= 4;
        return flags;
    }

    public static int DeferredQuery(int input)
    {
        int before = Collect();
        return Finish(input, before, ObserveQuery(before));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ObserveSnapshot(int before)
    {
        var owner = new AssemblyLoadContext("snapshot", true);
        Populate(owner);
        var snapshot = owner.Assemblies.ToArray();
        owner.Unload();
        int flags = Collect() == before + 1 ? 1 : 0;
        if (snapshot.Length == 1 && snapshot[0].FullName == Identity) flags |= 2;
        if (owner.Assemblies.Count() == 1) flags |= 4;
        return flags;
    }

    public static int Snapshot(int input)
    {
        int before = Collect();
        return Finish(input, before, ObserveSnapshot(before));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ObservePeers(AssemblyLoadContext left, AssemblyLoadContext right, int before)
    {
        int flags = Populate(left) && Populate(right) ? 1 : 0;
        var snapshot = left.Assemblies.ToArray();
        var deferred = right.Assemblies;
        right.Unload();
        left.Unload();
        if (Collect() == before + 1 && !deferred.Any()) flags |= 2;
        if (snapshot.Length == 1 && snapshot[0].FullName == Identity &&
            AssemblyLoadContext.GetLoadContext(snapshot[0]) == left &&
            left.Assemblies.Contains(snapshot[0]) && !right.Assemblies.Contains(snapshot[0])) flags |= 4;
        return flags;
    }

    public static int MixedOwners(int input)
    {
        int before = Collect();
        return Finish(input, before, ObservePeers(new Owner(), new Owner(), before));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Subscribe(int mode)
    {
        var owner = new Owner();
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("Catalog.dll")!;
        if (owner.LoadFromStream(stream).FullName != Identity) notifications = -100;
        stream.Close();
        if (mode == 1) owner.Unloading += owner.Record;
        if (mode == 2) owner.Unloading += owner.SubscribeAgain;
        if (mode == 4) AppDomain.CurrentDomain.ResourceResolve += owner.ResolveOnce;
        owner.Unload();
        if (mode == 3) owner.Unloading += owner.Record;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference WatchOwner(bool global)
    {
        var owner = new Owner();
        owner.Unloading += owner.SubscribeAgain;
        if (global) AppDomain.CurrentDomain.ResourceResolve += owner.ResolveOnce;
        owner.Unload();
        return new WeakReference(owner);
    }

    public static int SelfSubscription(int input)
    {
        notifications = 0;
        var self = WatchOwner(false);
        var global = WatchOwner(true);
        Collect();
        Collect();
        int flags = notifications == 2 ? 1 : 0;
        if (!self.IsAlive && global.IsAlive) flags |= 2;
        if (Assembly.GetExecutingAssembly().GetManifestResourceStream("Missing.bin") == null &&
            notifications == 3) flags |= 4;
        Collect();
        Collect();
        if (!global.IsAlive && !self.IsAlive) flags |= 8;
        return input ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference SubscribePeers(bool global, bool remove)
    {
        var source = new Owner();
        var listener = new Owner();
        source.Unload();
        listener.Unload();
        source.Unloading += listener.Record;
        listener.Unloading += source.Record;
        if (global) AppDomain.CurrentDomain.ResourceResolve += source.ResolveOnce;
        if (remove) source.Unloading -= listener.Record;
        return new WeakReference(listener);
    }

    public static int PeerSubscriptions(int input)
    {
        notifications = 0;
        var cycle = SubscribePeers(false, false);
        var live = SubscribePeers(true, false);
        var removed = SubscribePeers(true, true);
        GC.Collect(0);
        Collect();
        int flags = !cycle.IsAlive && !removed.IsAlive ? 1 : 0;
        if (live.IsAlive && notifications == 0) flags |= 2;
        if (Assembly.GetExecutingAssembly().GetManifestResourceStream("Missing.bin") == null &&
            notifications == 2) flags |= 4;
        Collect();
        Collect();
        if (!cycle.IsAlive && !live.IsAlive && !removed.IsAlive) flags |= 8;
        return input ^ flags;
    }

    // Retire the publishers before wiring them together so the test observes
    // event references, independent of any pending finalization.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Ring(int removals, bool extraRoot)
    {
        var source = new Owner();
        var middle = new Owner();
        var listener = new Owner();
        source.Unload();
        middle.Unload();
        listener.Unload();
        source.Unloading += middle.Record;
        source.Unloading += middle.Record;
        middle.Unloading += listener.Record;
        listener.Unloading += source.Record;
        AppDomain.CurrentDomain.ResourceResolve += source.ResolveOnce;
        if (extraRoot) AppDomain.CurrentDomain.ResourceResolve += middle.ResolveOnce;
        for (int i = 0; i < removals; ++i)
            source.Unloading -= middle.Record;
        return new WeakReference(listener);
    }

    public static int DuplicateSubscriptions(int input)
    {
        notifications = 0;
        var once = Ring(1, false);
        var twice = Ring(2, false);
        var again = Ring(3, false);
        var separate = Ring(2, true);
        GC.Collect(0);
        Collect();
        int flags = once.IsAlive && separate.IsAlive ? 1 : 0;
        if (!twice.IsAlive && !again.IsAlive && notifications == 0) flags |= 2;
        var requester = Assembly.GetExecutingAssembly();
        if (requester.GetManifestResourceStream("Missing.bin") == null && notifications == 5 &&
            requester.GetManifestResourceStream("Missing.bin") == null && notifications == 5) flags |= 4;
        Collect();
        if (!once.IsAlive && !twice.IsAlive && !again.IsAlive && !separate.IsAlive) flags |= 8;
        return input ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference MulticastRing(bool removePair)
    {
        var source = new Owner();
        var first = new Owner();
        var second = new Owner();
        source.Unload();
        first.Unload();
        second.Unload();
        Action<AssemblyLoadContext> pair = first.Record;
        pair += second.Record;
        source.Unloading += pair;
        source.Unloading += first.Record;
        second.Unloading += source.Record;
        AppDomain.CurrentDomain.ResourceResolve += source.ResolveOnce;
        if (removePair) source.Unloading -= pair;
        else source.Unloading -= first.Record;
        return new WeakReference(second);
    }

    public static int MulticastSubscriptions(int input)
    {
        notifications = 0;
        var single = MulticastRing(false);
        var pair = MulticastRing(true);
        Collect();
        int flags = single.IsAlive ? 1 : 0;
        if (!pair.IsAlive && notifications == 0) flags |= 2;
        if (Assembly.GetExecutingAssembly().GetManifestResourceStream("Missing.bin") == null &&
            notifications == 2) flags |= 4;
        Collect();
        if (!single.IsAlive && !pair.IsAlive) flags |= 8;
        return input ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference AttachResolvers(AssemblyLoadContext source, bool domain)
    {
        var first = new Owner();
        var second = new Owner();
        first.Unload();
        second.Unload();
        first.Next = second;
        if (domain)
        {
            AppDomain.CurrentDomain.AssemblyResolve += first.DomainDetach;
            AppDomain.CurrentDomain.AssemblyResolve += second.DomainContinue;
        }
        else
        {
            source.Resolving += first.Detach;
            source.Resolving += second.Continue;
        }
        return new WeakReference(second);
    }

    private static bool Miss(AssemblyLoadContext source)
    {
        try { source.LoadFromAssemblyName(new AssemblyName("MissingPayload")); }
        catch (FileNotFoundException) { return true; }
        return false;
    }

    private static int ResolvePair(int input, bool domain)
    {
        notifications = 0;
        var source = new AssemblyLoadContext("resolution", true);
        var watch = AttachResolvers(source, domain);
        Collect();
        int flags = watch.IsAlive ? 1 : 0;
        if (Miss(source) && notifications == 2) flags |= 2;
        if (Miss(source) && notifications == 2) flags |= 4;
        source.Unload();
        Collect();
        Collect();
        if (!watch.IsAlive) flags |= 8;
        return input ^ flags;
    }

    public static int ResolveSnapshot(int input) => ResolvePair(input, false);
    public static int DomainSnapshot(int input) => ResolvePair(input, true);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference AttachLoaders(bool nested, bool fail = false, bool byField = false)
    {
        var first = new Owner();
        var second = new Owner();
        first.Unload();
        second.Unload();
        first.Next = second;
        // Either use the dedicated throwing callback or select the outcome
        // from the first receiver's state after the collection in DispatchLoad.
        if (byField) first.FailLoad = fail;
        if (nested && fail && !byField) AppDomain.CurrentDomain.AssemblyLoad += first.ThrowOnNestedLoad;
        else if (fail && !byField) AppDomain.CurrentDomain.AssemblyLoad += first.ThrowOnLoad;
        else if (nested) AppDomain.CurrentDomain.AssemblyLoad += first.OnNestedLoad;
        else AppDomain.CurrentDomain.AssemblyLoad += first.OnLoad;
        AppDomain.CurrentDomain.AssemblyLoad += second.AfterLoad;
        return new WeakReference(second);
    }

    private static int LoadPair(int input, bool nested)
    {
        notifications = 0;
        int before = Collect();
        var watch = AttachLoaders(nested);
        Collect();
        int flags = watch.IsAlive ? 1 : 0;
        int order = nested ? 12345 : 145;
        var source = new AssemblyLoadContext("first", true);
        if (Populate(source) && notifications == order) flags |= 2;
        source.Unload();
        var retry = new AssemblyLoadContext("retry", true);
        if (Populate(retry) && notifications == order) flags |= 4;
        retry.Unload();
        Collect();
        if (Collect() == before && !watch.IsAlive) flags |= 8;
        return input ^ flags;
    }

    public static int LoadSnapshot(int input) => LoadPair(input, false);
    public static int NestedLoadSnapshot(int input) => LoadPair(input, true);

    private static int FailThenReload(int input, bool nested, bool byField = false)
    {
        notifications = 0;
        int before = Collect();
        var skipped = AttachLoaders(nested, true, byField);
        Collect();
        int flags = skipped.IsAlive ? 1 : 0;

        // A throwing handler stops this snapshot without undoing the load.
        var source = new AssemblyLoadContext("throwing", true);
        int interrupted = nested ? 1234 : 14;
        if (Populate(source) && notifications == interrupted &&
            Collect() == before + 1 && !skipped.IsAlive) flags |= 2;

        // Reusing the image must leave the fresh subscriptions intact.
        var next = AttachLoaders(nested, false, byField);
        if (Populate(source) && notifications == interrupted &&
            Collect() == before + 1 && next.IsAlive) flags |= 4;
        source.Unload();

        notifications = 0;
        var retry = new AssemblyLoadContext("recovered", true);
        bool recovered = Populate(retry) && notifications == (nested ? 12345 : 145);
        retry.Unload();
        Collect();
        if (recovered && Collect() == before && !next.IsAlive) flags |= 8;
        return input ^ flags;
    }

    public static int LoadFailure(int input) => FailThenReload(input, false);
    public static int NestedLoadFailure(int input) => FailThenReload(input, true);
    public static int FlaggedLoadFailure(int input) => FailThenReload(input, false, true);
    public static int FlaggedNestedLoadFailure(int input) => FailThenReload(input, true, true);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Owner MakeFlag(bool selected)
    {
        var owner = new Owner();
        owner.FailLoad = selected;
        owner.Unload();
        return owner;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ChangeFlag(ref bool flag, bool selected)
    {
        Collect();
        int bits = flag == selected ? 1 : 0;
        flag = !selected;
        Collect();
        return flag != selected ? bits | 2 : bits;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ForwardFlag(ref bool target, ref bool alias, bool selected)
    {
        int bits = ChangeFlag(ref target, selected);
        if (alias != selected) bits |= 4;
        alias = selected;
        if (target == selected) bits |= 8;
        return bits;
    }

    public static int OwnerAddress(int input)
    {
        bool selected = input < 0;
        // The borrowed field must keep the unloaded receiver alive on its own.
        ref bool flag = ref MakeFlag(selected).FailLoad;
        return input ^ ForwardFlag(ref flag, ref flag, selected);
    }

    public static int OwnerAddressPair(int input)
    {
        bool selected = input < 0;
        var first = MakeFlag(selected);
        var second = MakeFlag(selected);
        int bits = ChangeFlag(ref first.FailLoad, selected);
        if (second.FailLoad == selected && first.FailLoad != selected) bits |= 4;
        if (ChangeFlag(ref second.FailLoad, selected) == 3 && first.FailLoad == second.FailLoad) bits |= 8;
        return input ^ bits;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool ReadFlag(in bool flag)
    {
        Collect();
        return flag;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void SetFlag(out bool flag, bool selected)
    {
        Collect();
        flag = selected;
    }

    public static int OwnerDirected(int input)
    {
        bool selected = input < 0;
        var owner = MakeFlag(selected);
        int bits = ReadFlag(in owner.FailLoad) == selected ? 1 : 0;
        SetFlag(out owner.FailLoad, !selected);
        if (ReadFlag(in owner.FailLoad) != selected) bits |= 2;
        bool local;
        SetFlag(out local, selected);
        if (ReadFlag(in local) == selected) bits |= 4;
        if (ChangeFlag(ref local, selected) == 3 && local == owner.FailLoad) bits |= 8;
        return input ^ bits;
    }

    public static int OwnerFlags(int input)
    {
        var owner = new Owner();
        var peer = new Owner();
        owner.Next = peer;
        owner.Unload();
        peer.Unload();
        int flags = !owner.FailLoad && !peer.FailLoad ? 1 : 0;
        bool selected = input < 0;
        owner.FailLoad = selected;
        peer.FailLoad = !selected;
        Collect();
        if (owner.FailLoad == selected && owner.Next!.FailLoad != selected) flags |= 2;
        owner.FailLoad = !selected;
        if (owner.FailLoad == peer.FailLoad && owner.Next == peer) flags |= 4;
        owner.Next = null;
        try { _ = owner.Next!.FailLoad; }
        catch (NullReferenceException) { flags |= 8; }
        return input ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference AttachThrowing(AssemblyLoadContext source)
    {
        var handler = new Owner();
        handler.Unload();
        source.Resolving += handler.ThrowAfterCollection;
        return new WeakReference(handler);
    }

    public static int ResolveFailure(int input)
    {
        notifications = 0;
        var source = new AssemblyLoadContext("throw", true);
        var watch = AttachThrowing(source);
        Collect();
        int flags = watch.IsAlive ? 1 : 0;
        try { Miss(source); }
        catch (FileLoadException error)
        {
            if (error.InnerException is InvalidOperationException && notifications == 1) flags |= 2;
        }
        if (Miss(source) && notifications == 1) flags |= 4;
        source.Unload();
        Collect();
        Collect();
        if (!watch.IsAlive) flags |= 8;
        return input ^ flags;
    }

    private static int UnloadCycle(int input, int mode)
    {
        int before = Collect();
        notifications = 0;
        Subscribe(mode);
        int flags = Collect() == before ? 1 : 0;
        if (notifications == (mode == 3 ? 0 : 1)) flags |= 2;
        if (Collect() == before) flags |= 4;
        return input ^ flags;
    }

    public static int UnloadOnce(int input) => UnloadCycle(input, 1);
    public static int Resubscribe(int input) => UnloadCycle(input, 2);
    public static int AfterUnload(int input) => UnloadCycle(input, 3);

    private static bool Trigger()
    {
        var requester = Assembly.GetExecutingAssembly();
        return requester.GetManifestResourceStream("Missing.bin") == null && notifications == 1;
    }

    public static int GlobalDelegate(int input)
    {
        int before = Collect();
        notifications = 0;
        Subscribe(4);
        int flags = Collect() == before ? 1 : 0;
        if (Trigger() && Trigger()) flags |= 2;
        if (Collect() == before) flags |= 4;
        return input ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static ResolveEventHandler CreateDelegate()
    {
        var owner = new Owner();
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("Catalog.dll")!;
        if (owner.LoadFromStream(stream).FullName != Identity) notifications = -100;
        stream.Close();
        owner.Unload();
        return owner.ResolveOnce;
    }

    public static int LocalDelegate(int input)
    {
        int before = Collect();
        notifications = 0;
        var hook = CreateDelegate();
        int flags = Collect() == before ? 1 : 0;
        AppDomain.CurrentDomain.ResourceResolve += hook;
        if (Collect() == before && Trigger() && Trigger()) flags |= 2;
        AppDomain.CurrentDomain.ResourceResolve -= hook;
        if (Collect() == before) flags |= 4;
        return input ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Assembly Load(string image)
    {
        var owner = new AssemblyLoadContext("catalog", true);
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(image)!;
        var assembly = owner.LoadFromStream(stream);
        stream.Close();
        owner.Unload();
        return assembly;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Stream Open(string name) => Load("Catalog.dll").GetManifestResourceStream(name)!;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ObserveAssembly(int before)
    {
        var assembly = Load("Catalog.dll");
        int flags = Collect() == before + 1 ? 1 : 0;
        if (assembly.FullName == Identity && AssemblyLoadContext.GetLoadContext(assembly)!.IsCollectible)
            flags |= 2;
        if (assembly.GetManifestResourceStream("Neutral.bin")!.ReadByte() == 'O') flags |= 4;
        return flags;
    }

    public static int HeldAssembly(int input)
    {
        int before = Collect();
        return Finish(input, before, ObserveAssembly(before));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ObserveManifest(int before)
    {
        var stream = Open("Neutral.bin");
        int flags = Collect() == before + 1 ? 1 : 0;
        if (stream.ReadByte() == 'O') flags |= 2;
        stream.Close();
        if (Collect() == before + 1 && !stream.CanRead) flags |= 4;
        return flags;
    }

    public static int Manifest(int input)
    {
        int before = Collect();
        return Finish(input, before, ObserveManifest(before));
    }

    private static void Write(string name, Func<int, int> method)
    {
        var inputs = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
        Console.WriteLine("Retention\t" + name + "\t" +
            string.Join("\t", Array.ConvertAll(inputs, method.Invoke)));
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Write(nameof(BaseOwner), BaseOwner);
        Write(nameof(DerivedOwner), DerivedOwner);
        Write(nameof(DeferredQuery), DeferredQuery);
        Write(nameof(Snapshot), Snapshot);
        Write(nameof(MixedOwners), MixedOwners);
        Write(nameof(SelfSubscription), SelfSubscription);
        Write(nameof(PeerSubscriptions), PeerSubscriptions);
        Write(nameof(DuplicateSubscriptions), DuplicateSubscriptions);
        Write(nameof(MulticastSubscriptions), MulticastSubscriptions);
        Write(nameof(ResolveSnapshot), ResolveSnapshot);
        Write(nameof(DomainSnapshot), DomainSnapshot);
        Write(nameof(LoadSnapshot), LoadSnapshot);
        Write(nameof(NestedLoadSnapshot), NestedLoadSnapshot);
        Write(nameof(LoadFailure), LoadFailure);
        Write(nameof(NestedLoadFailure), NestedLoadFailure);
        Write(nameof(FlaggedLoadFailure), FlaggedLoadFailure);
        Write(nameof(FlaggedNestedLoadFailure), FlaggedNestedLoadFailure);
        Write(nameof(OwnerFlags), OwnerFlags);
        Write(nameof(OwnerAddress), OwnerAddress);
        Write(nameof(OwnerAddressPair), OwnerAddressPair);
        Write(nameof(OwnerDirected), OwnerDirected);
        Write(nameof(NestedFlags), NestedFlags);
        Write(nameof(ArrayFlagRoot), ArrayFlagRoot);
        Write(nameof(NestedFlagLifetime), NestedFlagLifetime);
        Write(nameof(ReplaceFlags), ReplaceFlags);
        Write(nameof(PackedFlags), PackedFlags);
        Write(nameof(ClassFlagConstructor), ClassFlagConstructor);
        Write(nameof(StructFlagConstructor), StructFlagConstructor);
        Write(nameof(ResolveFailure), ResolveFailure);
        Write(nameof(UnloadOnce), UnloadOnce);
        Write(nameof(Resubscribe), Resubscribe);
        Write(nameof(AfterUnload), AfterUnload);
        Write(nameof(GlobalDelegate), GlobalDelegate);
        Write(nameof(LocalDelegate), LocalDelegate);
        Write(nameof(HeldAssembly), HeldAssembly);
        Write(nameof(Manifest), Manifest);
        Write(nameof(CrossStreams), CrossStreams);
        Write(nameof(CrossWrappedStreams), CrossWrappedStreams);
        Write(nameof(CrossSets), CrossSets);
        Write(nameof(CrossManagers), CrossManagers);
        Write(nameof(ClosedSet), ClosedSet);
        Write(nameof(ClosedReader), ClosedReader);
        Write(nameof(ClosedBinary), ClosedBinary);
        Write(nameof(ClosedText), ClosedText);
        Write(nameof(Deflate), Deflate);
        Write(nameof(DeflateSync), DeflateSync);
        Write(nameof(GZipStreamOnly), GZipStreamOnly);
        Write(nameof(GZipSync), GZipSync);
        Write(nameof(ZLibStreamOnly), ZLibStreamOnly);
        Write(nameof(ZLibSync), ZLibSync);
        Write(nameof(BufferedSync), BufferedSync);
        Write(nameof(ClosedAlias), ClosedAlias);
        Write(nameof(LeaveOpen), LeaveOpen);
    }
}
