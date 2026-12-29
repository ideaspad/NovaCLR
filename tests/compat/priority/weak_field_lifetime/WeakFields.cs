using System;
using System.Runtime.CompilerServices;

internal class Witness
{
    internal int Value;
    internal Witness(int x) => Value = x;
}

internal sealed class Reborn : Witness
{
    internal static WeakReference<Witness> Early;
    internal static WeakReference<Reborn> Late;
    internal static Reborn Saved;
    internal static WeakReference Alias;
    internal static WeakReference<Witness> ChildAlias;
    internal static int Runs;
    internal static int Observed;
    internal WeakReference Self;
    internal WeakReference<Witness> Child;
    internal Witness Strong;

    internal Reborn(int x) : base(x)
    {
        Self = new WeakReference(this, true);
        Strong = new Witness(~x);
        Child = new WeakReference<Witness>(Strong, true);
    }

    ~Reborn()
    {
        ++Runs;
        if (!Early.TryGetTarget(out var dead) && dead == null) Observed |= 1;
        if (Late.TryGetTarget(out var live) && live == this) Observed |= 2;
        if (Self.IsAlive && Self.TrackResurrection && Self.Target == this) Observed |= 4;
        if (Child.TryGetTarget(out var child) && child == Strong && child.Value == ~Value) Observed |= 8;
        Saved = this;
    }
}

internal class Watch
{
    internal WeakReference Plain;
    internal WeakReference<Witness> Typed;
}

internal sealed class Renewed
{
    internal static Renewed Saved;
    internal static int Runs;
    internal static WeakReference<Renewed> Early;
    internal static WeakReference<Renewed> Late;
    internal int Stamp;

    internal Renewed(int value)
    {
        Stamp = value;
        Early = new WeakReference<Renewed>(this);
        Late = new WeakReference<Renewed>(this, true);
    }

    ~Renewed()
    {
        if (++Runs == 1)
        {
            Saved = this;
            GC.ReRegisterForFinalize(this);
        }
    }
}

internal struct WeakPair
{
    internal WeakReference Plain;
    internal WeakReference<Witness> Typed;
}

internal struct BoxedOwner
{
    internal Watch Holder;
    internal int Stamp;
}

public static class WeakFieldCases
{
    // Temporary wrappers must not consume the next entry's descriptor budget.
    public static int TemporaryWrappers(int x)
    {
        for (int i = 0; i < 15000; ++i)
            _ = new WeakReference(null, true);
        GC.KeepAlive(null);
        return x;
    }

    private static WeakReference raw;
    private static WeakReference<Witness> typed;
    private static Witness held;
    private static Watch owner;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Install(int x, bool alias)
    {
        var node = new Reborn(x);
        Reborn.Early = new WeakReference<Witness>(node, false);
        Reborn.Late = new WeakReference<Reborn>(node, true);
        if (alias)
        {
            Reborn.Alias = node.Self;
            Reborn.ChildAlias = node.Child;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int CheckAndRelease(int x, bool alias)
    {
        int flags = Reborn.Observed;
        if (Reborn.Late.TryGetTarget(out var saved) && saved == Reborn.Saved && saved.Value == x)
            flags |= 16;
        if (saved.Self.Target == saved && saved.Child.TryGetTarget(out var child) && child == saved.Strong)
            flags |= 32;
        if (!alias)
        {
            if (saved.Self.TrackResurrection && !saved.Self.IsAlive && saved.Self.Target == null) flags |= 128;
            if (!saved.Child.TryGetTarget(out var cleared) && cleared == null) flags |= 256;
            try { saved.Self.Target = saved; }
            catch (InvalidOperationException) { flags |= 512; }
            try { saved.Child.SetTarget(saved.Strong); }
            catch (InvalidOperationException) { flags |= 1024; }
        }
        else
        {
            Reborn.Alias.Target = null;
            Reborn.ChildAlias.SetTarget(null);
            if (!saved.Self.IsAlive && !saved.Child.TryGetTarget(out _)) flags |= 2048;
            Reborn.Alias = null;
            Reborn.ChildAlias = null;
        }
        Reborn.Saved = null;
        return flags;
    }

    public static int Resurrection(int x) => Run(x, false);
    public static int StrongAlias(int x) => Run(x, true);

    private static int Run(int x, bool alias)
    {
        Reborn.Runs = Reborn.Observed = 0;
        Install(x, alias);
        GC.Collect();
        GC.WaitForPendingFinalizers();
        GC.Collect();
        int flags = CheckAndRelease(x, alias);
        GC.Collect();
        GC.WaitForPendingFinalizers();
        if (Reborn.Runs == 1 && !Reborn.Early.TryGetTarget(out _) &&
            !Reborn.Late.TryGetTarget(out var gone) && gone == null) flags |= 64;
        Reborn.Early = null;
        Reborn.Late = null;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void SetStatic(int x)
    {
        var value = new Witness(x);
        raw = new WeakReference(value, x < 0);
        typed = new WeakReference<Witness>(value, x >= 0);
        GC.Collect();
        if (raw.Target != value || !typed.TryGetTarget(out var seen) || seen != value)
            throw new InvalidOperationException();
        GC.KeepAlive(value);
    }

    public static int StaticAliases(int x)
    {
        SetStatic(x);
        GC.Collect();
        int flags = !raw.IsAlive && raw.TrackResurrection == (x < 0) && raw.Target == null ? 1 : 0;
        if (!typed.TryGetTarget(out var gone) && gone == null) flags |= 2;
        var copy = typed;
        var value = new Witness(~x);
        copy.SetTarget(value);
        raw.Target = value;
        GC.Collect();
        if (typed.TryGetTarget(out var seen) && seen == value && raw.Target == seen) flags |= 4;
        copy.SetTarget(null);
        raw.Target = null;
        if (!typed.TryGetTarget(out seen) && seen == null && !raw.IsAlive) flags |= 8;
        GC.KeepAlive(value);
        typed = null;
        raw = null;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void SetInstance(int x)
    {
        var value = new Witness(x);
        owner = new Watch();
        owner.Plain = new WeakReference(value, x < 0);
        owner.Typed = new WeakReference<Witness>(value, true);
        GC.KeepAlive(value);
    }

    public static int InstanceAliases(int x)
    {
        SetInstance(x);
        GC.Collect();
        int flags = !owner.Plain.IsAlive && !owner.Typed.TryGetTarget(out _) ? 1 : 0;
        var value = new Witness(~x);
        owner.Plain.Target = value;
        owner.Typed.SetTarget(value);
        GC.Collect();
        if (owner.Typed.TryGetTarget(out var seen) && seen == value && owner.Plain.Target == value)
            flags |= 2;
        var alias = owner.Typed;
        owner = null;
        GC.Collect();
        if (alias.TryGetTarget(out seen) && seen == value) flags |= 4;
        GC.KeepAlive(value);
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static object BoxHolder(Witness value)
    {
        var watch = new Watch();
        watch.Typed = new WeakReference<Witness>(value, true);
        watch.Plain = new WeakReference(value);
        return new BoxedOwner { Holder = watch, Stamp = value.Value };
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadBox(object box, Witness value)
    {
        GC.Collect();
        var owner = (BoxedOwner)box;
        var copy = owner;
        owner.Holder = null;
        GC.Collect();
        return copy.Holder.Plain.Target == value && copy.Holder.Typed.TryGetTarget(out var hit) &&
               hit == value && copy.Stamp == value.Value ? 1 : 0;
    }

    public static int BoxedOwnerRoot(int x)
    {
        var value = new Witness(x);
        var box = BoxHolder(value);
        return x ^ ReadBox(box, value);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static object BoxPair(Witness value)
    {
        var pair = new WeakPair();
        pair.Typed = new WeakReference<Witness>(value, true);
        pair.Plain = new WeakReference(value);
        var box = (object)pair;
        pair.Typed = null;
        pair.Plain = null;
        return box;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadPair(object box, Witness value)
    {
        GC.Collect();
        var pair = (WeakPair)box;
        int flags = pair.Typed.TryGetTarget(out var first) && first == value ? 1 : 0;
        if (pair.Plain.Target == value) flags |= 2;
        var copy = pair;
        copy.Plain.Target = null;
        copy.Typed.SetTarget(null);
        pair = default;
        GC.Collect();
        var original = (WeakPair)box;
        if (!original.Plain.IsAlive && !original.Typed.TryGetTarget(out var gone) && gone == null)
            flags |= 4;
        GC.KeepAlive(value);
        return flags;
    }

    public static int BoxedWrappers(int x)
    {
        var value = new Witness(x);
        var box = BoxPair(value);
        return x ^ ReadPair(box, value);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakPair[] UnrootedPair(int x)
    {
        var pair = new WeakPair[1];
        var value = new Witness(x);
        pair[0].Plain = new WeakReference(value, false);
        pair[0].Typed = new WeakReference<Witness>(value, true);
        return pair;
    }

    public static int ArrayWrappers(int x)
    {
        var pairs = UnrootedPair(x);
        GC.Collect();
        int flags = !pairs[0].Plain.IsAlive && !pairs[0].Typed.TryGetTarget(out _) ? 1 : 0;
        var next = new Witness(~x);
        pairs[0].Typed.SetTarget(next);
        pairs[0].Plain.Target = next;
        GC.Collect();
        if (pairs[0].Typed.TryGetTarget(out var hit) && hit == next && pairs[0].Plain.Target == next)
            flags |= 2;
        GC.KeepAlive(next);
        return x ^ flags;
    }

    public static int NullWrapper(int x)
    {
        var watch = new Watch();
        int flags = 0;
        try { _ = watch.Plain.Target; }
        catch (NullReferenceException) { flags |= 1; }
        try { watch.Typed.SetTarget(null); }
        catch (NullReferenceException) { flags |= 2; }
        var node = new Witness(x);
        watch.Typed = new WeakReference<Witness>(node);
        watch.Typed = null;
        GC.Collect();
        try { _ = watch.Typed.TryGetTarget(out _); }
        catch (NullReferenceException) { flags |= 4; }
        GC.KeepAlive(node);
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Register(int x) => _ = new Renewed(x);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Drop(int x)
    {
        int flags = Renewed.Runs == 1 && !Renewed.Early.TryGetTarget(out _) ? 1 : 0;
        if (Renewed.Late.TryGetTarget(out var saved) && saved == Renewed.Saved && saved.Stamp == x)
            flags |= 2;
        Renewed.Saved = null;
        return flags;
    }

    public static int Requeue(int x)
    {
        Renewed.Runs = 0;
        Register(x);
        GC.Collect();
        GC.WaitForPendingFinalizers();
        int flags = Drop(x);
        GC.Collect();
        GC.WaitForPendingFinalizers();
        if (Renewed.Runs == 2) flags |= 4;
        GC.Collect();
        if (!Renewed.Late.TryGetTarget(out var gone) && gone == null) flags |= 8;
        Renewed.Early = Renewed.Late = null;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Attach(Watch watch, Witness target)
    {
        watch.Plain = new WeakReference(target);
        watch.Typed = new WeakReference<Witness>(target, true);
    }

    public static int OldOwner(int x)
    {
        var watch = new Watch();
        GC.Collect();
        GC.Collect();
        var target = new Witness(x);
        Attach(watch, target);
        GC.Collect(0);
        int flags = watch.Plain.Target == target && watch.Typed.TryGetTarget(out var value) &&
                    value == target ? 1 : 0;
        var other = new Witness(~x);
        Attach(watch, other);
        GC.Collect(0);
        if (watch.Plain.Target == other && watch.Typed.TryGetTarget(out value) && value == other)
            flags |= 2;
        GC.KeepAlive(target);
        GC.KeepAlive(other);
        return x ^ flags;
    }

    // Publish and Resume deliberately use separate method plans on one image.
    public static int Publish(int x)
    {
        owner = new Watch();
        held = new Witness(x);
        Attach(owner, held);
        raw = new WeakReference(held, true);
        typed = new WeakReference<Witness>(held, true);
        return x;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int CheckImage()
    {
        GC.Collect();
        int flags = owner.Plain.Target == held && owner.Typed.TryGetTarget(out var first) && first == held ? 1 : 0;
        if (raw.Target == held && typed.TryGetTarget(out var persistent) && persistent == held)
            flags |= 4;
        held = null;
        return flags;
    }

    public static int Resume(int x)
    {
        int flags = CheckImage();
        GC.Collect();
        if (!owner.Plain.IsAlive && !owner.Typed.TryGetTarget(out _)) flags |= 2;
        if (!raw.IsAlive && !typed.TryGetTarget(out _)) flags |= 8;
        held = new Witness(x);
        raw.Target = held;
        typed.SetTarget(held);
        owner.Typed.SetTarget(held);
        owner.Plain.Target = held;
        return x ^ flags;
    }

    // Invoked in the consumer's five-input order in one loaded image.
    public static int AcrossEntries(int x)
    {
        int flags = 0;
        if (x != 0)
        {
            GC.Collect();
            if (raw.Target == held && typed.TryGetTarget(out var value) && value == held) flags |= 1;
            if (owner.Plain.Target == held && owner.Typed.TryGetTarget(out var item) && item == held) flags |= 2;
        }
        held = new Witness(x);
        owner = new Watch();
        raw = owner.Plain = new WeakReference(held, false);
        typed = owner.Typed = new WeakReference<Witness>(held, true);
        return x ^ flags;
    }
}

public static class UnsupportedWeakFields
{
    [ThreadStatic] private static WeakReference thread;

    public static int ThreadSlot(int x)
    {
        thread = new WeakReference(null);
        return thread.IsAlive ? ~x : x;
    }

    public static int FieldBorrow(int x)
    {
        var watch = new Watch();
        ref var field = ref watch.Typed;
        field = new WeakReference<Witness>(null);
        return field.TryGetTarget(out _) ? ~x : x;
    }
}
