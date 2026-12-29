using System;
using Strong = System.Runtime.InteropServices.GCHandle<int[]>;
using Weak = System.Runtime.InteropServices.WeakGCHandle<int[]>;
using Pinned = System.Runtime.InteropServices.PinnedGCHandle<int[]>;

public static class Resource32Cases
{
    public static int StrongAlias(int x)
    {
        var h = new Strong(new int[2]);
        h.Target[0] = x;
        Strong alias = Strong.FromIntPtr(Strong.ToIntPtr(h));
        var other = new Strong(h.Target);
        int result = 0;
        if (alias.IsAllocated && h.Equals(alias) && !h.Equals(other)) result ^= 1;
        if (!alias.Equals((object)null) && !other.Equals((object)new object())) result ^= 2;
        alias.Target = new int[1];
        alias.Target[0] = ~x;
        GC.Collect();
        result ^= unchecked(h.Target[0] * 7 + other.Target[0] * 11);
        h.Dispose();
        other.Dispose();
        if (alias.IsAllocated && !h.IsAllocated && !other.IsAllocated) result ^= 4;
        return result;
    }

    public static int PinAlias(int x)
    {
        var pin = new Pinned(new int[3]);
        Pinned alias = Pinned.FromIntPtr(Pinned.ToIntPtr(pin));
        alias.Target[1] = x;
        int result = pin.IsAllocated && pin.Equals(alias) ? 17 : 0;
        if (!alias.Equals((object)null)) result ^= 32;
        GC.Collect();
        result ^= pin.Target[1];
        alias.Target = new int[2];
        GC.Collect();
        result ^= pin.Target.Length;
        pin.Dispose();
        return result ^ (pin.IsAllocated ? 1 : 2);
    }

    public static int WeakAlias(int x)
    {
        int[] a = new int[1];
        a[0] = x;
        var weak = new Weak(a, x < 0);
        var alias = Weak.FromIntPtr(Weak.ToIntPtr(weak));
        int result = alias.Equals(weak) && weak.IsAllocated ? 17 : 0;
        if (!weak.Equals((object)null)) result ^= 2;
        GC.Collect();
        if (alias.TryGetTarget(out int[] first) && first == a) result ^= first[0];
        alias.SetTarget(null);
        if (!weak.TryGetTarget(out first) && first == null) result ^= 4;
        weak.SetTarget(a);
        if (alias.TryGetTarget(out int[] b) && b == a) result ^= 8;
        GC.KeepAlive(a);
        weak.Dispose();
        return result ^ (weak.IsAllocated ? 1 : 2);
    }

    public static int NullTargets(int x)
    {
        var strong = new Strong(null);
        var pin = new Pinned(null);
        var weak = new Weak(null, false);
        int result = x;
        if (strong.IsAllocated && strong.Target == null) result ^= 1;
        if (pin.IsAllocated && pin.Target == null) result ^= 2;
        if (weak.IsAllocated && !weak.TryGetTarget(out int[] t) && t == null) result ^= 4;
        strong.Dispose();
        pin.Dispose();
        weak.Dispose();
        return result;
    }

    public static int OnlyStrongRoot(int x)
    {
        var strong = new Strong(new int[1]);
        strong.Target[0] = x;
        var weak = new Weak(strong.Target, false);
        GC.Collect();
        if (!weak.TryGetTarget(out int[] a) || a != strong.Target) return 0;
        int result = a[0] ^ 1;
        weak.SetTarget(null);
        strong.Dispose();
        GC.Collect();
        if (!weak.TryGetTarget(out a) && a == null) result ^= 2;
        weak.Dispose();
        return result;
    }

    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
    private static nint NewHandle(int mode, int x)
    {
        int[] value = new int[1];
        value[0] = x;
        if (mode == 1) return Strong.ToIntPtr(new Strong(value));
        if (mode == 2) return Pinned.ToIntPtr(new Pinned(value));
        return Weak.ToIntPtr(new Weak(value, x < 0));
    }

    public static int CollectAcrossFrames(int x)
    {
        nint strongId = NewHandle(1, x);
        nint pinId = NewHandle(2, ~x);
        nint weakId = NewHandle(3, x);
        GC.Collect();
        var strong = Strong.FromIntPtr(strongId);
        var pin = Pinned.FromIntPtr(pinId);
        var weak = Weak.FromIntPtr(weakId);
        int result = unchecked(strong.Target[0] * 3 + pin.Target[0] * 7);
        if (!weak.TryGetTarget(out int[] old) && old == null) result ^= 37;
        weak.SetTarget(pin.Target);
        GC.Collect();
        if (weak.TryGetTarget(out int[] live) && live == pin.Target) result ^= 11;
        weak.Dispose();
        strong.Dispose();
        pin.Dispose();
        return result;
    }

    public static int DisposeTwice(int x)
    {
        var a = new Strong(new int[1]);
        var b = new Pinned(new int[1]);
        var c = new Weak(new int[1], true);
        a.Dispose();
        b.Dispose();
        c.Dispose();
        a.Dispose();
        b.Dispose();
        c.Dispose();
        if (a.Equals(default(Strong)) && !a.IsAllocated) x ^= 1;
        if (b.Equals(default(Pinned)) && !b.IsAllocated) x ^= 2;
        if (c.Equals(default(Weak)) && !c.IsAllocated) x ^= 4;
        return x;
    }

    public static int HashAndUsing(int x)
    {
        int[] value = new int[2];
        using var a = new Strong(value);
        using var b = new Pinned(value);
        using var c = new Weak(value, false);
        var aa = a;
        var bb = b;
        var cc = c;
        if (a.GetHashCode() == aa.GetHashCode()) x ^= 1;
        if (b.GetHashCode() == bb.GetHashCode()) x ^= 2;
        if (c.GetHashCode() == cc.GetHashCode()) x ^= 4;
        return x;
    }

    public static int DefaultCookies(int x)
    {
        Strong strong = default;
        Pinned pin = default;
        Weak weak = default;
        try { if (!Strong.FromIntPtr(Strong.ToIntPtr(strong)).IsAllocated) x ^= 1; }
        catch (InvalidOperationException) { x ^= 2; }
        try { if (!Pinned.FromIntPtr(Pinned.ToIntPtr(pin)).IsAllocated) x ^= 4; }
        catch (InvalidOperationException) { x ^= 8; }
        try { if (!Weak.FromIntPtr(Weak.ToIntPtr(weak)).IsAllocated) x ^= 16; }
        catch (InvalidOperationException) { x ^= 32; }
        return x;
    }
}
