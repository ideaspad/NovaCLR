using System;
using System.Runtime.CompilerServices;

internal sealed class Epoch
{
    internal static Epoch Saved;
    internal static WeakReference<Epoch> Early;
    internal static WeakReference Late;
    internal static int Calls;
    internal static int First;
    internal static int Second;
    internal static int Registration;

    internal int Stamp;
    internal WeakReference Back;
    internal WeakReference<Epoch> Typed;

    ~Epoch()
    {
        int flags = GC.GetGeneration(this);
        if (!Early.TryGetTarget(out var first) && first == null) flags |= 4;
        if (Late.Target == this) flags |= 8;
        if (Back.IsAlive && Back.Target == this) flags |= 16;
        if (Typed.TryGetTarget(out var current) && current == this) flags |= 32;
        if (Back.TrackResurrection) flags |= 64;
        if (++Calls == 1)
        {
            First = flags;
            Saved = this;
            if (Registration != 1) GC.ReRegisterForFinalize(this);
        }
        else
        {
            Second = flags;
        }
    }
}

internal struct Pair
{
    internal WeakReference Plain;
    internal WeakReference<Epoch> Typed;
}

public static class GenerationCases
{
    private static WeakReference old;
    private static WeakReference<Epoch> pair;
    private static Epoch root;

    private static void Drain(int generation)
    {
        GC.Collect(generation);
        GC.WaitForPendingFinalizers();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Publish(int x, WeakReference plain, WeakReference<Epoch> typed, bool hold)
    {
        var item = new Epoch { Stamp = x, Back = plain, Typed = typed };
        plain.Target = item;
        typed.SetTarget(item);
        Epoch.Early = new WeakReference<Epoch>(item);
        Epoch.Late = new WeakReference(item, true);
        if (hold) root = item;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Transfer(int x, int earlyAge, int lateAge, bool hold)
    {
        var plain = new WeakReference(null, true);
        for (int g = 0; g < earlyAge; ++g) GC.Collect(g);
        var typed = new WeakReference<Epoch>(null, true);
        for (int g = 0; g < lateAge; ++g) GC.Collect(earlyAge + g);
        Publish(x, plain, typed, hold);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Seed()
    {
        old = new WeakReference(null, true);
        pair = new WeakReference<Epoch>(null, true);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void HandOff(int x)
    {
        Publish(x, old, pair, false);
        old = null;
        pair = null;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Pair MakePair() => new Pair
    {
        Plain = new WeakReference(null, true),
        Typed = new WeakReference<Epoch>(null, true)
    };

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void FromBox(int x)
    {
        object box = MakePair();
        GC.Collect(0);
        GC.Collect(1);
        var local = (Pair)box;
        Publish(x, local.Plain, local.Typed, false);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void FromArray(int x)
    {
        var items = new Pair[1];
        items[0] = MakePair();
        GC.Collect(0);
        var local = items[0];
        Publish(x, local.Plain, local.Typed, false);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Release(int x)
    {
        var item = Epoch.Saved;
        int flags = item != null && item.Stamp == x && Epoch.Late.Target == item ? 1 : 0;
        if (item.Back.Target == item) flags |= 2;
        if (item.Typed.TryGetTarget(out var value) && value == item) flags |= 4;
        try { item.Back.Target = item; flags |= 8; }
        catch (InvalidOperationException) { }
        try { item.Typed.SetTarget(item); flags |= 16; }
        catch (InvalidOperationException) { }
        if (Epoch.Registration == 1) GC.ReRegisterForFinalize(item);
        if (Epoch.Registration == 2) GC.SuppressFinalize(item);
        Epoch.Saved = null;
        return flags;
    }

    private static int Observe(int x, int before, int after, int source, bool hold, int registration = 0)
    {
        Drain(2);
        Epoch.First = Epoch.Second = Epoch.Calls = 0;
        Epoch.Registration = registration;
        if (source == 1)
        {
            Seed();
            for (int g = 0; g < after; ++g) GC.Collect(g);
            HandOff(x);
        }
        else if (source == 2) FromBox(x);
        else if (source == 3) FromArray(x);
        else Transfer(x, before, after, hold);

        Drain(0);
        if (hold)
        {
            if (root == null) return -2000;
            root = null;
            Drain(0);
            if (Epoch.Calls != 0) return -2001;
            Drain(1);
        }
        if (Epoch.Calls != 1) return -2002;
        int observed = Release(x);
        Drain(0);
        if (Epoch.Calls != 1) return -2003;
        Drain(1);
        if (hold)
        {
            if (Epoch.Calls != 1) return -2004;
            Drain(2);
        }
        if (registration == 2)
        {
            if (Epoch.Calls != 1 || Epoch.Late.IsAlive) return -2008;
            Drain(2);
            if (Epoch.Calls != 1 || Epoch.Late.IsAlive) return -2009;
            Epoch.Early = null;
            Epoch.Late = null;
            return x ^ (Epoch.First | (observed << 16));
        }
        if (Epoch.Calls != 2) return -2005;
        Drain(1);
        if (Epoch.Calls != 2 || !Epoch.Late.IsAlive) return -2006;
        Drain(2);
        if (Epoch.Calls != 2 || Epoch.Late.IsAlive) return -2007;
        Epoch.Early = null;
        Epoch.Late = null;
        return x ^ (Epoch.First | (Epoch.Second << 8) | (observed << 16));
    }

    public static int Young(int x) => Observe(x, 0, 0, 0, false);
    public static int Promoted(int x) => Observe(x, 0, 1, 0, false);
    public static int Tenured(int x) => Observe(x, 0, 2, 0, false);
    public static int Split(int x) => Observe(x, 2, 0, 0, false);
    public static int Mixed(int x) => Observe(x, 1, 1, 0, false);
    public static int StaticOne(int x) => Observe(x, 0, 1, 1, false);
    public static int StaticTwo(int x) => Observe(x, 0, 2, 1, false);
    public static int OldOwner(int x) => Observe(x, 0, 2, 0, true);

    public static int Boxed(int x) => Observe(x, 0, 0, 2, false);
    public static int Array(int x) => Observe(x, 0, 0, 3, false);
    public static int Rearm(int x) => Observe(x, 0, 2, 0, false, 1);
    public static int Cancel(int x) => Observe(x, 0, 2, 0, false, 2);

    public static int PlainAge(int x)
    {
        var weak = new WeakReference(null, true);
        int age = GC.GetGeneration((object)weak);
        GC.Collect(0);
        age = age * 10 + GC.GetGeneration((object)weak);
        GC.Collect(1);
        return x ^ (age * 10 + GC.GetGeneration((object)weak));
    }

    public static int TypedAge(int x)
    {
        var weak = new WeakReference<Epoch>(null, true);
        int age = GC.GetGeneration(weak);
        GC.Collect(0);
        age = age * 10 + GC.GetGeneration(weak);
        GC.Collect(1);
        return x ^ (age * 10 + GC.GetGeneration(weak));
    }

    public static int ReadOnly(int x)
    {
        var weak = new WeakReference(null, true);
        var typed = new WeakReference<Epoch>(null, true);
        long before = GC.GetAllocatedBytesForCurrentThread();
        int one = GC.GetGeneration((object)weak);
        int two = GC.GetGeneration(typed);
        long after = GC.GetAllocatedBytesForCurrentThread();
        int mask = one == 0 && two == 0 ? 1 : 0;
        if (before == after) mask |= 2;
        GC.Collect(0);
        if (GC.GetGeneration((object)weak) == 1 && GC.GetGeneration(typed) == 1) mask |= 4;
        return x ^ mask;
    }

    public static int Overloads(int x)
    {
        var weak = new WeakReference(null, true);
        GC.Collect(0);
        GC.Collect(1);
        var target = new object();
        weak.Target = target;
        int mask = GC.GetGeneration((object)weak) == 2 && GC.GetGeneration(weak) == 0 ? 1 : 0;
        GC.Collect(0);
        if (GC.GetGeneration((object)weak) == 2 && GC.GetGeneration(weak) == 1) mask |= 2;
        GC.KeepAlive(target);
        weak.Target = null;
        try { GC.GetGeneration(weak); }
        catch (ArgumentException) { mask |= 4; }
        if (GC.GetGeneration((object)weak) == 2) mask |= 8;
        return x ^ mask;
    }

    // Multiple public invocations share the image, while each local lifetime ends on return.
    public static int StaticResume(int x)
    {
        int mask = 0;
        if (x != 0)
        {
            if (GC.GetGeneration((object)old) == 1) mask |= 1;
            if (GC.GetGeneration(pair) == 1) mask |= 2;
        }
        Seed();
        GC.Collect(0);
        return x ^ mask;
    }
}

public static class RejectedGenerations
{
    public static int Table(int x)
    {
        var table = new ConditionalWeakTable<object, object>();
        return GC.GetGeneration(table) ^ x;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Read(object value) => GC.GetGeneration(value);

    public static int Erased(int x) => Read(new WeakReference(null, true)) ^ x;
}
