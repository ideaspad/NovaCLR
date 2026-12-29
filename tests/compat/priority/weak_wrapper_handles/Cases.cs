using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

internal sealed class Seed
{
    internal readonly int Stamp;
    internal static int Seen;
    internal static int Calls;
    internal static object Held;

    internal Seed(int x) => Stamp = x;

    ~Seed()
    {
        Seen = Stamp;
        if (++Calls == 1)
        {
            Held = this;
            GC.ReRegisterForFinalize(this);
        }
    }
}

internal sealed class Packet<T>
{
    internal int Number;
    public Packet(int x) => Number = x;
}

public static class WeakOwners
{
    private static object early;
    private static object late;
    private static object observer;

    private static void Drain()
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
    }

    public static int Local(int x)
    {
        var value = new int[] { x };
        var wrapper = new WeakReference(value);
        var h = GCHandle.Alloc(wrapper);
        Drain();
        if (h.Target == null) return -1;
        h.Free();
        GC.KeepAlive(value);
        return x ^ 11;
    }

    public static int Alias(int x)
    {
        var value = new int[] { x };
        var wrapper = new WeakReference(value, true);
        var h = GCHandle.Alloc(wrapper, GCHandleType.Normal);
        var clone = (WeakReference)h.Target;
        Drain();
        if (h.Target != wrapper || clone != wrapper || clone.Target != value || !clone.TrackResurrection) return -2;
        if (!object.ReferenceEquals(h.Target, wrapper)) return -3;
        clone.Target = null;
        if (wrapper.IsAlive) return -4;
        h.Free();
        GC.KeepAlive(value);
        return x ^ 13;
    }

    public static int CastOnly(int x)
    {
        var h = GCHandle.Alloc(new object());
        if (h.Target is WeakReference || h.Target is WeakReference<Seed>) return -5;
        h.Free();
        return x ^ 17;
    }

    public static int Typed(int x)
    {
        var value = new int[] { x };
        var wrapper = new WeakReference<int[]>(value);
        var h = GCHandle.Alloc(wrapper);
        Drain();
        var copy = (WeakReference<int[]>)h.Target;
        if (!copy.TryGetTarget(out var item) || item != value || item[0] != x) return -6;
        copy.SetTarget(null);
        if (wrapper.TryGetTarget(out item) || item != null) return -7;
        h.Free();
        GC.KeepAlive(value);
        return x ^ 19;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Make(int x)
    {
        var value = new Seed(x);
        var first = new WeakReference(value);
        var second = new WeakReference<Seed>(value, true);
        early = GCHandle.Alloc(first);
        late = GCHandle.Alloc(second);
        observer = GCHandle.Alloc(second, GCHandleType.Weak);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Check(bool alive)
    {
        var a = (GCHandle)early;
        var b = (GCHandle)late;
        var c = (GCHandle)observer;
        var first = (WeakReference)a.Target;
        var second = (WeakReference<Seed>)b.Target;
        if (b.Target != c.Target || first == null || second == null || first.IsAlive) return false;
        if (second.TryGetTarget(out var item) != alive) return false;
        if (alive) return item.Stamp == int.MaxValue;
        return item == null;
    }

    public static int Start(int x)
    {
        if (x == int.MaxValue)
        {
            Drain();
            Seed.Calls = 0;
            Make(x);
        }
        return x ^ 23;
    }

    public static int Collect(int x)
    {
        if (x == 0)
        {
            Drain();
            if (Seed.Calls != 1 || Seed.Seen != int.MaxValue || !Check(true)) return -11;
            Drain();
            if (Seed.Calls != 1 || !Check(true)) return -12;
            Seed.Held = null;
        }
        return x ^ 29;
    }

    public static int Resume(int x)
    {
        if (x == 0)
        {
            Drain();
            if (Seed.Calls != 2 || !Check(true)) return -13;
            Drain();
            if (!Check(false)) return -14;
            var a = (GCHandle)early;
            var b = (GCHandle)late;
            a.Free();
            b.Free();
            early = late = null;
        }
        return x ^ 31;
    }

    public static int Released(int x)
    {
        if (x == 0)
        {
            Drain();
            var h = (GCHandle)observer;
            if (h.Target != null) return -15;
            h.Free();
            observer = null;
        }
        return x ^ 37;
    }

    public static int Identity(int x)
    {
        var item = new Packet<int>(x);
        var wrapper = new WeakReference<Packet<int>>(item, true);
        var h = GCHandle.Alloc(null);
        h.Target = wrapper;
        object boxed = h.Target;
        if (boxed is WeakReference || boxed is WeakReference<object> ||
            boxed is WeakReference<Packet<uint>>) return -20;
        var correct = boxed as WeakReference<Packet<int>>;
        if (correct == null || correct != wrapper) return -21;
        if (!correct.TryGetTarget(out var copy) || copy.Number != x) return -22;
        try
        {
            var wrong = (WeakReference<Packet<uint>>)boxed;
            GC.KeepAlive(wrong);
            return -23;
        }
        catch (InvalidCastException) { }
        h.Target = null;
        if (h.Target is WeakReference<Packet<int>>) return -24;
        if ((WeakReference<Packet<int>>)h.Target != null) return -25;
        h.Free();
        GC.KeepAlive(item);
        return x ^ 41;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Borrow(WeakReference<int[]> wrapper, int x)
    {
        Drain();
        var array = new int[] { x };
        wrapper.SetTarget(array);
        Drain();
        bool found = wrapper.TryGetTarget(out var copy);
        GC.KeepAlive(array);
        return found && copy == array && copy[0] == x;
    }

    public static int Borrowed(int x)
    {
        var h = GCHandle.Alloc(new WeakReference<int[]>(null));
        var alias = GCHandle.FromIntPtr(GCHandle.ToIntPtr(h));
        var wrapper = (WeakReference<int[]>)alias.Target;
        h.Free();
        if (!Borrow(wrapper, x)) return -31;
        Drain();
        if (wrapper.TryGetTarget(out var gone) || gone != null) return -32;
        return x ^ 43;
    }

    private static WeakReference outer;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Attach(int x)
    {
        var wrapper = new WeakReference<int[]>(new int[] { x });
        var h = GCHandle.Alloc(null);
        h.Target = wrapper;
        early = h;
        late = GCHandle.Alloc(wrapper, GCHandleType.Weak);
        observer = GCHandle.Alloc(null, GCHandleType.WeakTrackResurrection);
        outer = new WeakReference(wrapper, true);
    }

    public static int Publish(int x)
    {
        if (x == int.MaxValue) Attach(x);
        return x ^ 47;
    }

    public static int Change(int x)
    {
        if (x == 0)
        {
            Drain();
            var owner = (GCHandle)early;
            var old = (GCHandle)late;
            var current = (WeakReference<int[]>)owner.Target;
            if (old.Target != current || outer.Target != current || current == null) return -41;
            if (current.TryGetTarget(out var value) || value != null) return -42;
            if (GC.GetGeneration(current) == 0 ||
                GC.GetGeneration(owner.Target) != GC.GetGeneration(current)) return -43;
            var next = new WeakReference<Packet<uint>>(null, true);
            var alias = GCHandle.FromIntPtr(GCHandle.ToIntPtr(owner));
            alias.Target = next;
            var watch = (GCHandle)observer;
            watch.Target = next;
            if (owner.Target != next || watch.Target != next || old.Target == next) return -44;
        }
        return x ^ 53;
    }

    public static int Clear(int x)
    {
        if (x == 0)
        {
            Drain();
            var owner = (GCHandle)early;
            var old = (GCHandle)late;
            var watch = (GCHandle)observer;
            if (outer.Target != null || old.Target != null || watch.Target != owner.Target) return -51;
            var wrapper = (WeakReference<Packet<uint>>)owner.Target;
            if (wrapper == null || owner.Target is WeakReference<Packet<int>>) return -52;
            var value = new Packet<uint>(int.MinValue);
            wrapper.SetTarget(value);
            Drain();
            if (!wrapper.TryGetTarget(out var target) || target != value) return -53;
            owner.Target = null;
            owner.Free();
            old.Free();
            early = late = null;
            outer = null;
            GC.KeepAlive(value);
        }
        return x ^ 59;
    }

    public static int Expired(int x)
    {
        if (x == 0)
        {
            Drain();
            var watch = (GCHandle)observer;
            if (!watch.IsAllocated || watch.Target != null) return -61;
            watch.Free();
            observer = null;
        }
        return x ^ 61;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Self()
    {
        var wrapper = new WeakReference(null);
        wrapper.Target = wrapper;
        var h = GCHandle.Alloc(wrapper);
        Drain();
        var copy = (WeakReference)h.Target;
        if (copy.Target == copy) outer = new WeakReference(copy);
        h.Free();
    }

    public static int Cycle(int x)
    {
        Self();
        Drain();
        if (outer == null || outer.Target != null) return -71;
        outer = null;
        return x ^ 67;
    }
}

public static class WrongOwners
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static object Take(object box)
    {
        var h = (GCHandle)box;
        object wrapper = h.Target;
        h.Free();
        GC.Collect();
        return wrapper;
    }

    public static int Untyped(int x)
    {
        var holder = GCHandle.Alloc(new WeakReference(null, true));
        var wrong = (WeakReference<object>)Take(holder);
        return wrong.TryGetTarget(out var item) ? x : 0;
    }

    public static int Typed(int x)
    {
        var holder = GCHandle.Alloc(new WeakReference<Seed>(null));
        return ((WeakReference)Take(holder)).IsAlive ? x : 0;
    }

    public static int SameWidth(int x)
    {
        var holder = GCHandle.Alloc(new WeakReference<Packet<int>>(null));
        var wrong = (WeakReference<Packet<uint>>)Take(holder);
        return wrong.TryGetTarget(out var item) ? x : 0;
    }
}
