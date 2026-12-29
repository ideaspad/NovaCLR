using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Threading;

public static class WeakEventCases
{
    private delegate void Notice(int x);

    private sealed class Publisher
    {
        public event Action<int> Changed;
        public Action<int> Saved;
        public event Notice Tick;
        public Publisher Copy() => (Publisher)MemberwiseClone();
        public void TickOnce(int x) => Tick?.Invoke(x);
        public Action<int> Current() => Changed;
        public void ClearTick() => Tick = null;
        public void Fire(int x) => Changed?.Invoke(x);
        public void Clear() => Changed = null;
        public void Store() => Saved = Changed;
        public void Drop() => Saved = null;
        public bool Holds(object d) => ReferenceEquals(d, Changed);
    }

    private sealed class Listener
    {
        public void Add(int x) => total += x + 41;
        public void Tail(int x) => total += x + 73;
        public Publisher Source;
        public void Detach(int x)
        {
            Source.Changed -= Detach;
            GC.Collect();
            total += x + 17;
        }
    }

    private static int total;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Subscribe(Publisher p, Listener listener, bool clone)
    {
        Action<int> h = listener.Add;
        p.Changed += h;
        return new WeakReference(clone ? h.Clone() : h);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Matches(Publisher p, WeakReference weak) => p.Holds(weak.Target);

    public static int SharedSlot(int x)
    {
        total = 0;
        var p = new Publisher();
        // Keep the receiver alive after dropping the last delegate alias.
        var l = new Listener();
        var watch = Subscribe(p, l, false);
        GC.Collect();
        if (!watch.IsAlive || !Matches(p, watch)) return -1;
        p.Store();
        p.Changed -= l.Add;
        GC.Collect();
        if (!watch.IsAlive) return -2;
        p.Fire(x);
        p.Drop();
        GC.Collect();
        p.Fire(x);
        l.Tail(x);
        return watch.IsAlive ? -3 : total;
    }

    public static int CloneOnly(int x)
    {
        total = 0;
        var p = new Publisher();
        var l = new Listener();
        var watch = Subscribe(p, l, true);
        GC.Collect();
        p.Fire(x);
        return watch.IsAlive ? -4 : total;
    }

    public static int Multicast(int x)
    {
        total = 0;
        var p = new Publisher();
        var l = new Listener();
        var watch = Subscribe(p, l, false);
        p.Changed += l.Tail;
        GC.Collect();
        if (!watch.IsAlive) return -5;
        p.Fire(x);
        p.Changed -= l.Add;
        GC.Collect();
        p.Fire(x);
        return watch.IsAlive ? -6 : total;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference<Action<int>> GenericWatch(Publisher p)
    {
        Action<int> h = new Listener().Add;
        p.Changed += h;
        return new WeakReference<Action<int>>(h);
    }

    public static int Generic(int x)
    {
        total = 0;
        var p = new Publisher();
        var watch = GenericWatch(p);
        GC.Collect();
        if (!watch.TryGetTarget(out var current)) return -7;
        current(x);
        p.Fire(x);
        return total;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference WithClosure(Publisher p, bool remove)
    {
        var l = new Listener();
        Action<int> h = v => l.Add(v);
        p.Changed += h;
        if (remove) p.Changed -= (Action<int>)h.Clone();
        return new WeakReference(h.Target);
    }

    public static int Closures(int x)
    {
        total = 0;
        var p = new Publisher();
        var live = WithClosure(p, false);
        var dead = WithClosure(p, true);
        GC.Collect();
        if (!live.IsAlive || dead.IsAlive) return -8;
        p.Fire(x);
        p.Clear();
        GC.Collect();
        p.Fire(x);
        return live.IsAlive ? -9 : total;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference SubscribeOnce(Publisher p)
    {
        var listener = new Listener { Source = p };
        Action<int> first = listener.Detach;
        p.Changed += first;
        p.Changed += new Listener().Tail;
        return new WeakReference(first, true);
    }

    public static int CallbackBoundary(int x)
    {
        total = 0;
        var p = new Publisher();
        var watch = SubscribeOnce(p);
        GC.Collect();
        if (!watch.IsAlive) return -10;
        p.Fire(x);
        GC.Collect();
        p.Fire(x);
        return watch.IsAlive ? -11 : total;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Cycle() => SubscribeOnce(new Publisher());

    public static int Orphan(int x)
    {
        var watch = Cycle();
        GC.Collect();
        return watch.IsAlive ? -12 : x ^ 255;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Snapshot(Publisher p, WeakReference first, int x)
    {
        p.Changed += new Listener().Tail;
        Delegate[] singles = p.Current().GetInvocationList();
        p.Clear();
        GC.Collect();
        if (!first.IsAlive) return null;
        ((Action<int>)singles[0])(x);
        ((Action<int>)singles[1])(x);
        return first;
    }

    public static int SnapshotRelease(int x)
    {
        total = 0;
        var p = new Publisher();
        var watch = Snapshot(p, Subscribe(p, new Listener(), false), x);
        GC.Collect();
        p.Fire(x);
        return watch == null || watch.IsAlive ? -13 : total;
    }

    public static int CopyPublisher(int x)
    {
        total = 0;
        var p = new Publisher();
        var watch = Subscribe(p, new Listener(), false);
        var copy = p.Copy();
        p.Clear();
        GC.Collect();
        if (!watch.IsAlive || !Matches(copy, watch)) return -14;
        copy.Fire(x);
        copy.Clear();
        GC.Collect();
        p.Fire(x);
        copy.Fire(x);
        return watch.IsAlive ? -15 : total;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference CopyList(Publisher p)
    {
        p.Changed += new Listener().Add;
        p.Changed += new Listener().Tail;
        // A multicast clone is distinct, but still has the original dispatch target.
        var first = new WeakReference(p.Current());
        p.Saved = (Action<int>)p.Current().Clone();
        p.Clear();
        return first;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void FireAndDrop(Publisher p, int x)
    {
        p.Saved(x);
        p.Drop();
    }

    public static int DistinctMulticast(int x)
    {
        total = 0;
        var p = new Publisher();
        var original = CopyList(p);
        GC.Collect();
        if (!original.IsAlive) return -16;
        FireAndDrop(p, x);
        GC.Collect();
        p.Fire(x);
        return original.IsAlive ? -26 : total;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference CloneGraph(Publisher p, bool intermediate)
    {
        p.Changed += new Listener().Add;
        p.Changed += new Listener().Tail;
        var original = p.Current();
        var middle = (Action<int>)original.Clone();
        p.Saved = (Action<int>)middle.Clone();
        p.Clear();
        return new WeakReference(intermediate ? middle : original);
    }

    public static int CloneOfClone(int x)
    {
        total = 0;
        var first = new Publisher();
        var second = new Publisher();
        var origin = CloneGraph(first, false);
        var middle = CloneGraph(second, true);
        GC.Collect();
        int flags = (origin.IsAlive ? 1 : 0) + (middle.IsAlive ? 2 : 0);
        FireAndDrop(first, x);
        FireAndDrop(second, x);
        GC.Collect();
        first.Fire(x);
        second.Fire(x);
        if (origin.IsAlive || middle.IsAlive) return -27;
        return flags ^ total;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static object Register(Publisher p, bool track)
    {
        Action<int> handler = new Listener().Tail;
        p.Changed += handler;
        var watch = GCHandle.Alloc(handler, track ? GCHandleType.WeakTrackResurrection : GCHandleType.Weak);
        watch.Target = null;
        watch.Target = handler;
        return watch;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool ReadHandle(Publisher p, object value)
    {
        var watch = (GCHandle)value;
        return p.Holds(watch.Target);
    }

    public static int WeakHandle(int x)
    {
        total = 0;
        var p = new Publisher();
        var watch = (GCHandle)Register(p, x < 0);
        GC.Collect();
        if (!ReadHandle(p, watch)) return -17;
        p.Fire(x);
        p.Clear();
        GC.Collect();
        p.Fire(x);
        bool dead = watch.Target == null;
        watch.Free();
        return dead ? total : -18;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference<Notice> NamedWatch(Publisher p)
    {
        var watch = new WeakReference<Notice>(null);
        Notice handler = new Listener().Tail;
        p.Tick += handler;
        watch.SetTarget(handler);
        return watch;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool InvokeNamed(WeakReference<Notice> watch, int x)
    {
        if (!watch.TryGetTarget(out Notice handler)) return false;
        handler(x);
        return true;
    }

    public static int Named(int x)
    {
        total = 0;
        var p = new Publisher();
        var watch = NamedWatch(p);
        GC.Collect();
        if (!InvokeNamed(watch, x)) return -19;
        p.TickOnce(x);
        p.ClearTick();
        GC.Collect();
        p.TickOnce(x);
        return InvokeNamed(watch, x) ? -20 : total;
    }

    private static Action<int> saved;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Save(Publisher p)
    {
        var handler = new Action<int>(new Listener().Add);
        saved = handler;
        p.Changed += handler;
        p.Changed -= handler;
        return new WeakReference(handler);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void DropStatic(int x)
    {
        saved(x);
        saved = null;
    }

    public static int StaticAlias(int x)
    {
        total = 0;
        var p = new Publisher();
        var weak = Save(p);
        GC.Collect();
        if (!weak.IsAlive) return -21;
        DropStatic(x);
        GC.Collect();
        p.Fire(x);
        return weak.IsAlive ? -22 : total;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Retarget(Publisher p, WeakReference watch)
    {
        Action<int> h = new Listener().Add;
        p.Changed += h;
        watch.Target = h;
        GC.Collect();
        return p.Holds(watch.Target);
    }

    public static int Rebind(int x)
    {
        total = 0;
        var p = new Publisher();
        var watch = new WeakReference(p);
        if (!Retarget(p, watch)) return -23;
        p.Fire(x);
        p.Clear();
        GC.Collect();
        if (watch.Target != null) return -24;
        watch.Target = p;
        GC.Collect();
        return ReferenceEquals(watch.Target, p) ? total : -25;
    }

    private static Publisher bus;

    public static int StorePublisher(int x)
    {
        total = 0;
        bus = new Publisher();
        var watch = Subscribe(bus, new Listener(), false);
        GC.Collect();
        bus.Fire(x);
        return Matches(bus, watch) ? total : -28;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Recover(Publisher p) => new WeakReference(p.Current());

    public static int ReopenPublisher(int x)
    {
        total = 0;
        if (bus == null) return -29;
        var p = bus;
        var watch = Recover(p);
        GC.Collect();
        if (!watch.IsAlive || !Matches(p, watch)) return -30;
        p.Fire(x);
        p.Clear();
        GC.Collect();
        if (watch.IsAlive) return -31;
        Subscribe(p, new Listener(), false);
        return total;
    }

    public static int OutputSlot(int x)
    {
        total = 0;
        var p = new Publisher();
        var watch = GenericWatch(p);
        // Keep two real alternative addresses in the same method for the
        // invariant out-slot tests. Notice has the same Invoke signature.
        Notice other = new Listener().Tail;
        object alias = p;
        Interlocked.CompareExchange(ref other, null, null);
        Interlocked.CompareExchange(ref alias, null, null);
        if (!watch.TryGetTarget(out Action<int> handler)) return -32;
        handler(x);
        other(x);
        p.Fire(x);
        return ReferenceEquals(alias, p) ? total : -33;
    }
}
