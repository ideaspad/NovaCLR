using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

internal static class Ledger
{
    internal static int Calls;
    internal static int Ages;
    internal static int Mode;
    internal static int Stamp;
    internal static object Saved;
    internal static WeakReference Early;
    internal static WeakReference Late;
    internal static object Handle;
    internal static WeakReference<Ticket<int>> Typed;

    internal static void Enter(object self, int stamp)
    {
        ++Calls;
        Ages = 10 * Ages + GC.GetGeneration(self);
        Stamp = stamp;
        if (Calls != 1) return;
        Saved = self;
        if (Mode == 1 || Mode == 3) GC.ReRegisterForFinalize(self);
        if (Mode == 2 || Mode == 4) GC.SuppressFinalize(self);
    }
}

internal sealed class Ticket<T>
{
    internal int Stamp;
    public Ticket(int x) => Stamp = x;
    ~Ticket() => Ledger.Enter(this, Stamp);
}

internal sealed class Looped<T>
{
    internal int Stamp;
    internal static int Calls;
    internal static int Ages;
    internal static object Saved;
    internal static int Seen;

    public Looped(int x) => Stamp = x;
    ~Looped()
    {
        Seen = Stamp;
        Ages = Ages * 10 + GC.GetGeneration(this);
        if (++Calls == 1)
        {
            Saved = this;
            GC.ReRegisterForFinalize(this);
        }
    }
}

internal sealed class Shell<T> { }

internal sealed class Holder
{
    internal WeakReference<Ticket<int>> Item;
}

internal sealed class Packet<T>
{
    internal int Payload;
    public Packet(int x) => Payload = x;
}

internal sealed class Bound<T> where T : class { }

internal static class Vault<T>
{
    internal static T Value;
}

public static class WeakCycles
{
    private static void Drain(int g)
    {
        GC.Collect(g);
        GC.WaitForPendingFinalizers();
    }

    private static void Begin(int mode)
    {
        Ledger.Saved = null;
        Drain(2);
        Ledger.Calls = Ledger.Ages = Ledger.Stamp = 0;
        Ledger.Mode = mode;
    }

    private static void Watch(object item)
    {
        Ledger.Early = new WeakReference(item);
        Ledger.Late = new WeakReference(item, true);
        Ledger.Handle = GCHandle.Alloc(item, GCHandleType.WeakTrackResurrection);
        GC.SuppressFinalize(item);
        GC.ReRegisterForFinalize(item);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Make(int x) => Watch(new Ticket<int>(x));

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void MakeTyped(int x)
    {
        var item = new Ticket<int>(x);
        Watch(item);
        Ledger.Typed = new WeakReference<Ticket<int>>(item, true);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Check(bool alive, int x)
    {
        var handle = (GCHandle)Ledger.Handle;
        var value = handle.Target;
        return Ledger.Late.TrackResurrection && Ledger.Late.Target == value &&
            (value != null) == alive && Ledger.Stamp == x && !Ledger.Early.IsAlive;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool CheckTyped(bool alive, int x)
    {
        var found = Ledger.Typed.TryGetTarget(out var item);
        return found == alive && item == Ledger.Late.Target && (!found || item.Stamp == x);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Release(int mode)
    {
        if (mode == 2 || mode == 4 || mode == 5) GC.ReRegisterForFinalize(Ledger.Saved);
        if (mode == 4) GC.ReRegisterForFinalize(Ledger.Saved);
        if (mode == 3) GC.SuppressFinalize(Ledger.Saved);
        Ledger.Saved = null;
    }

    private static int Cycle(int x, int mode)
    {
        Begin(mode);
        MakeTyped(x);
        Drain(0);
        if (Ledger.Calls != 1 || Ledger.Ages != 1 || !Check(true, x)) return -51;
        if (!CheckTyped(true, x)) return -52;
        Release(mode);
        Drain(0);
        if (Ledger.Calls != 1 || !Check(true, x)) return -53;
        if (!CheckTyped(true, x)) return -54;
        Drain(1);
        bool again = mode == 1 || mode == 4 || mode == 5;
        if (Ledger.Calls != (again ? 2 : 1) || !Check(again, x)) return -55;
        if (!CheckTyped(again, x)) return -56;
        Drain(1);
        if (!Check(again, x)) return -57;
        Drain(2);
        if (!Check(false, x)) return -58;
        if (!CheckTyped(false, x)) return -59;
        var handle = (GCHandle)Ledger.Handle;
        handle.Free();
        Ledger.Handle = null;
        Ledger.Early = Ledger.Late = null;
        return x ^ Ledger.Ages;
    }

    public static int Observe(int x) => Cycle(x, 1);
    public static int Suppress(int x) => Cycle(x, 2);
    public static int Reverse(int x) => Cycle(x, 3);
    public static int Twice(int x) => Cycle(x, 4);
    public static int Restore(int x) => Cycle(x, 5);

    public static int Baseline(int x)
    {
        Begin(1);
        Make(x);
        Drain(0);
        if (Ledger.Calls != 1 || !Check(true, x)) return -61;
        Release(1);
        Drain(0);
        if (Ledger.Calls != 1 || !Check(true, x)) return -62;
        Drain(1);
        if (Ledger.Calls != 2 || !Check(true, x)) return -63;
        Drain(2);
        if (!Check(false, x)) return -64;
        var handle = (GCHandle)Ledger.Handle;
        handle.Free();
        Ledger.Handle = null;
        Ledger.Early = Ledger.Late = null;
        return x ^ Ledger.Ages;
    }

    public static int Narrow(int x)
    {
        var item = new Ticket<int>(x);
        GC.SuppressFinalize(item);
        var weak = new WeakReference<Ticket<int>>(item, true);
        GC.Collect(0);
        if (!weak.TryGetTarget(out var captured) || captured != item || captured.Stamp != x) return -71;
        weak.SetTarget(null);
        if (weak.TryGetTarget(out captured) || captured != null) return -72;
        weak.SetTarget(item);
        GC.KeepAlive(item);
        return x ^ 43;
    }

    public static int Long(int x)
    {
        var item = new Ticket<long>(x);
        GC.SuppressFinalize(item);
        var weak = new WeakReference<Ticket<long>>(item, false);
        GC.Collect(0);
        if (!weak.TryGetTarget(out var captured) || captured != item || captured.Stamp != x) return -73;
        GC.KeepAlive(item);
        return x ^ 47;
    }

    private static WeakReference<Looped<int>> old;
    private static WeakReference<Looped<uint>> young;
    private static WeakReference oldShort;
    private static WeakReference youngShort;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void MakeOld(int x)
    {
        var value = new Looped<int>(x);
        old = new WeakReference<Looped<int>>(value, true);
        oldShort = new WeakReference(value);
        GC.Collect(0);
        GC.KeepAlive(value);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void MakeYoung(int x)
    {
        var value = new Looped<uint>(x);
        young = new WeakReference<Looped<uint>>(value, true);
        youngShort = new WeakReference(value);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Found(int x, int expected)
    {
        int seen = 0;
        if (old.TryGetTarget(out var a) && a.Stamp == x) seen |= 1;
        if (young.TryGetTarget(out var b) && b.Stamp == ~x) seen |= 2;
        return seen == expected && (a != null) == ((expected & 1) != 0) &&
            (b != null) == ((expected & 2) != 0);
    }

    private static int Interleave(int x, bool cancel)
    {
        Drain(2);
        Looped<int>.Calls = Looped<uint>.Calls = Looped<int>.Ages = Looped<uint>.Ages = 0;
        MakeOld(x);
        MakeYoung(~x);
        Drain(0);
        if (!Found(x, 3) || !oldShort.IsAlive || youngShort.IsAlive ||
            Looped<int>.Calls != 0 || Looped<uint>.Ages != 1 || Looped<uint>.Seen != ~x) return -101;
        Looped<uint>.Saved = null;
        Drain(0);
        if (!Found(x, 3) || Looped<uint>.Calls != 1 || Looped<int>.Calls != 0) return -102;
        Drain(1);
        if (!Found(x, 3) || oldShort.IsAlive || Looped<int>.Seen != x ||
            Looped<int>.Ages != 2 || Looped<uint>.Ages != 12) return -103;
        if (cancel) GC.SuppressFinalize(Looped<int>.Saved);
        Looped<int>.Saved = null;
        Drain(1);
        if (!Found(x, 3) || Looped<int>.Calls != 1 || Looped<uint>.Calls != 2) return -104;
        Drain(2);
        if (!Found(x, cancel ? 0 : 1) || Looped<int>.Ages != (cancel ? 2 : 22)) return -105;
        Drain(2);
        if (!Found(x, 0) || Looped<uint>.Calls != 2) return -106;
        return x ^ (Looped<int>.Ages * 100 + Looped<uint>.Ages);
    }

    public static int Interleaved(int x) => Interleave(x, false);
    public static int InterleavedCancel(int x) => Interleave(x, true);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference<Ticket<int>> Link(int x)
    {
        var item = new Ticket<int>(x);
        GC.SuppressFinalize(item);
        return new WeakReference<Ticket<int>>(item, true);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Read(WeakReference<Ticket<int>> link, Ticket<int> output, bool alive, int x)
    {
        if (!link.TryGetTarget(out output)) return !alive && output == null;
        return alive && output.Stamp == x;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Bind(WeakReference<Ticket<int>> link, int x)
    {
        var next = new Ticket<int>(x);
        GC.SuppressFinalize(next);
        if (!Read(link, next, false, x)) return false;
        link.SetTarget(next);
        GC.Collect(0);
        var okay = Read(link, null, true, x);
        GC.KeepAlive(next);
        return okay;
    }

    public static int Reuse(int x)
    {
        var link = Link(~x);
        Drain(0);
        if (!Bind(link, x)) return -111;
        Drain(0);
        if (!Read(link, null, true, x)) return -112;
        Drain(1);
        if (!Read(link, null, false, x)) return -113;
        return x ^ 53;
    }

    public static int Field(int x)
    {
        var box = new Holder { Item = Link(~x) };
        Drain(0);
        if (!Bind(box.Item, x)) return -121;
        Drain(0);
        if (!Read(box.Item, null, true, x)) return -122;
        Drain(1);
        if (!Read(box.Item, null, false, x)) return -123;
        return x ^ 59;
    }

    public static int Empty(int x)
    {
        var weak = new WeakReference<Shell<string>>(null, true);
        Drain(0);
        return x ^ (!weak.TryGetTarget(out var item) && item == null ? 61 : 0);
    }

    public static int Nested(int x)
    {
        var item = new Ticket<Packet<int>>(x);
        GC.SuppressFinalize(item);
        var weak = new WeakReference<Ticket<Packet<int>>>(item, true);
        GC.Collect(0);
        if (!weak.TryGetTarget(out var read) || read != item || read.Stamp != x) return -131;
        GC.KeepAlive(item);
        return x ^ 67;
    }

    public static int Vector(int x)
    {
        var item = new Ticket<int[]>(x);
        GC.SuppressFinalize(item);
        var weak = new WeakReference<Ticket<int[]>>(item, true);
        GC.Collect(0);
        if (!weak.TryGetTarget(out var read) || read != item || read.Stamp != x) return -132;
        GC.KeepAlive(item);
        return x ^ 71;
    }

    public static int OutputSlot(int x)
    {
        var a = new Packet<int>(x);
        var b = new Packet<uint>(~x);
        var c = new Packet<long>(x + 2);
        var left = new WeakReference<Packet<int>>(a, true);
        var right = new WeakReference<Packet<uint>>(b, true);
        var wide = new WeakReference<Packet<long>>(c, false);
        var any = new WeakReference<object>(a, false);
        bool ok = left.TryGetTarget(out var signed);
        ok &= right.TryGetTarget(out var unsigned);
        ok &= wide.TryGetTarget(out var other);
        ok &= any.TryGetTarget(out var root);
        if (!ok || signed != a || unsigned != b || other != c || root != signed) return -141;
        if (signed.Payload != x || unsigned.Payload != ~x || other.Payload != x + 2) return -142;
        return x ^ 73;
    }

    public static int PairHold(int x)
    {
        Drain(2);
        Looped<int>.Calls = Looped<uint>.Calls = Looped<int>.Ages = Looped<uint>.Ages = 0;
        MakeOld(x);
        MakeYoung(~x);
        Drain(1);
        if (!Found(x, 3) || Looped<int>.Calls != 1 || Looped<uint>.Calls != 1) return -171;
        Drain(2);
        if (!Found(x, 3) || Looped<int>.Calls != 1 || Looped<uint>.Calls != 1) return -172;
        GC.SuppressFinalize(Looped<int>.Saved);
        Looped<int>.Saved = null;
        Drain(2);
        if (!Found(x, 2) || Looped<int>.Calls != 1 || Looped<uint>.Calls != 1) return -173;
        Looped<uint>.Saved = null;
        Drain(2);
        if (!Found(x, 2) || Looped<int>.Calls != 1 || Looped<uint>.Calls != 2) return -174;
        Drain(2);
        if (!Found(x, 0) || Looped<int>.Seen != x || Looped<uint>.Seen != ~x) return -175;
        return x ^ 97;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference<Bound<string>> MakeBound()
        => new WeakReference<Bound<string>>(null, true);

    public static int Constrained(int x)
    {
        Drain(0);
        var weak = MakeBound();
        return x ^ (!weak.TryGetTarget(out var result) && result == null ? 79 : 0);
    }

    public static int ObjectSlot(int x)
    {
        var item = new Packet<int>(x);
        var other = new Packet<uint>(~x);
        Vault<object>.Value = item;
        Looped<uint>.Saved = other;
        GC.Collect(0);
        if (Vault<object>.Value != item || Looped<uint>.Saved != other) return -181;
        if (Vault<object>.Value == Looped<uint>.Saved) return -182;
        Vault<object>.Value = null;
        Looped<uint>.Saved = null;
        return x ^ 101;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Secondary(bool alive)
    {
        var handle = (GCHandle)Vault<object>.Value;
        var copy = GCHandle.FromIntPtr(GCHandle.ToIntPtr(handle));
        return copy.IsAllocated && copy.Target == (alive ? Ledger.Late.Target : null);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Rebind(int x)
    {
        var handle = (GCHandle)Vault<object>.Value;
        var item = new Packet<int>(x);
        handle.Target = item;
        GC.Collect(0);
        if (handle.Target != item) return false;
        handle.Free();
        Vault<object>.Value = null;
        return !handle.IsAllocated;
    }

    public static int Publish(int x)
    {
        if (x == int.MaxValue)
        {
            Begin(1);
            MakeTyped(x);
            Drain(0);
            if (Ledger.Ages != 1 || !Check(true, x) || !CheckTyped(true, x)) return -151;
            Vault<object>.Value = GCHandle.Alloc(Ledger.Saved, GCHandleType.Weak);
            Release(1);
        }
        return x ^ 83;
    }

    public static int Resume(int x)
    {
        if (x == 0)
        {
            Drain(0);
            if (!Check(true, int.MaxValue) || !CheckTyped(true, int.MaxValue)) return -161;
            if (!Secondary(true)) return -165;
            Drain(1);
            if (!Check(true, int.MaxValue) || !CheckTyped(true, int.MaxValue)) return -162;
            if (!Secondary(false)) return -166;
            Drain(2);
            if (!Check(false, int.MaxValue) || !CheckTyped(false, int.MaxValue)) return -163;
            if (!Rebind(x)) return -167;
            var handle = (GCHandle)Ledger.Handle;
            handle.Free();
            Ledger.Handle = null;
            Ledger.Early = Ledger.Late = null;
        }
        if (Ledger.Ages != 12 || Ledger.Calls != 2) return -164;
        return x ^ 89;
    }
}

public static class RejectedCookies
{
    public static int Free(int x)
    {
        if (x == int.MaxValue)
        {
            var first = GCHandle.Alloc(null, GCHandleType.WeakTrackResurrection);
            Ledger.Handle = first;
            first.Free();
            Vault<object>.Value = GCHandle.Alloc(null, GCHandleType.Weak);
        }
        return x ^ 103;
    }

    // NovaCLR only. The reference program never follows a stale cookie.
    public static int Stale(int x)
    {
        var first = (GCHandle)Ledger.Handle;
        var invalid = GCHandle.FromIntPtr(GCHandle.ToIntPtr(first));
        return invalid.IsAllocated ? 1 : 0;
    }

    public static int Recover(int x)
    {
        if (x == 0)
        {
            var other = (GCHandle)Vault<object>.Value;
            if (!other.IsAllocated || other.Target != null) return -191;
            other.Free();
            Vault<object>.Value = null;
            Ledger.Handle = null;
        }
        return x ^ 107;
    }
}
