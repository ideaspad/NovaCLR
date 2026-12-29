using System;
using System.Runtime.CompilerServices;

internal sealed class Item<T>
{
    internal int Number;
    public Item(int x) => Number = x;
}

internal sealed class Journal
{
    internal WeakReference<Item<int>> Typed;
}

internal sealed class Erased
{
    internal object Any;
}

internal sealed class JournalArray
{
    internal object[] Vector;
}

internal sealed class Log<T> where T : class
{
    public Log() { }
    internal WeakReference<T> Value;
}

internal sealed class Partition<T> where T : class
{
    public Partition() { }
    internal WeakReference<T>[] Slots;
    internal object Latest;
}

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

internal sealed class Keeper
{
    internal Log<Seed> Early;
    internal object View;
    internal object[] Copies;
    internal WeakReference<Seed>[] Late;
}

internal sealed class Records
{
    internal WeakReference<Item<int>>[] Slots;
}

public static class WeakContainers
{
    private static Journal root;

    private static void Drain()
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
    }

    public static int Typed(int x)
    {
        var value = new Item<int>(x);
        var journal = new Journal { Typed = new WeakReference<Item<int>>(value, true) };
        Drain();
        if (!journal.Typed.TryGetTarget(out var item) || item.Number != x) return -1;
        GC.KeepAlive(value);
        return x ^ 11;
    }

    public static int Any(int x)
    {
        var value = new Item<int>(x);
        var journal = new Erased { Any = new WeakReference<Item<int>>(value, true) };
        Drain();
        var alias = (WeakReference<Item<int>>)journal.Any;
        if (!alias.TryGetTarget(out var item) || item.Number != x) return -2;
        GC.KeepAlive(value);
        return x ^ 13;
    }

    public static int Vector(int x)
    {
        var value = new Item<int>(x);
        var journal = new JournalArray { Vector = new object[] { new WeakReference<Item<int>>(value, true) } };
        Drain();
        var alias = (WeakReference<Item<int>>)journal.Vector[0];
        if (!alias.TryGetTarget(out var item) || item.Number != x) return -3;
        GC.KeepAlive(value);
        return x ^ 17;
    }

    public static int LocalVector(int x)
    {
        var value = new Item<int>(x);
        var array = new object[] { new WeakReference<Item<int>>(value) };
        Drain();
        var alias = (WeakReference<Item<int>>)array[0];
        if (!alias.TryGetTarget(out var item) || item.Number != x) return -4;
        GC.KeepAlive(value);
        return x ^ 19;
    }

    public static int Generic(int x)
    {
        var value = new Item<int>(x);
        var journal = new Log<Item<int>> { Value = new WeakReference<Item<int>>(value) };
        Drain();
        if (!journal.Value.TryGetTarget(out var item) || item.Number != x) return -5;
        GC.KeepAlive(value);
        return x ^ 23;
    }

    public static int Array(int x)
    {
        var value = new Item<int>(x);
        var array = new WeakReference<Item<int>>[] { new WeakReference<Item<int>>(value) };
        Drain();
        if (!array[0].TryGetTarget(out var item) || item.Number != x) return -6;
        GC.KeepAlive(value);
        return x ^ 29;
    }

    public static int Initial(int x)
    {
        root = new Journal { Typed = new WeakReference<Item<int>>(new Item<int>(x), true) };
        return x ^ 31;
    }

    public static int Cleared(int x)
    {
        Drain();
        if (root == null || root.Typed == null || root.Typed.TryGetTarget(out var item) || item != null) return -7;
        return x ^ 37;
    }

    public static int Flat(int x)
    {
        var value = new Journal();
        var journal = new Log<Journal> { Value = new WeakReference<Journal>(value) };
        Drain();
        if (!journal.Value.TryGetTarget(out var item) || item != value) return -9;
        GC.KeepAlive(value);
        return x ^ 43;
    }

    public static int Nested(int x)
    {
        var value = new Item<int>(x);
        var inner = new WeakReference<Item<int>>(value, true);
        var outer = new WeakReference(inner);
        Drain();
        if (GC.GetGeneration(outer) != GC.GetGeneration(inner)) return -8;
        GC.KeepAlive(inner);
        GC.KeepAlive(value);
        return x ^ 41;
    }

    public static int GenericArray(int x)
    {
        var item = new Item<int>(x);
        var log = new Partition<Item<int>>
        {
            Slots = new[] { new WeakReference<Item<int>>(item), null }
        };
        Drain();
        if (!log.Slots[0].TryGetTarget(out var actual) || actual != item) return -22;
        object[] view = log.Slots;
        view[1] = view[0];
        view[0] = null;
        Drain();
        if (log.Slots[0] != null || !log.Slots[1].TryGetTarget(out actual) || actual != item) return -23;
        GC.KeepAlive(item);
        return x ^ 83;
    }

    public static int ErasedField(int x)
    {
        var log = new Partition<Journal> { Latest = "before" };
        var target = new Journal();
        log.Latest = new WeakReference<Journal>(target);
        Drain();
        if (log.Latest is not WeakReference<Journal> weak || !weak.TryGetTarget(out var item) || item != target) return -24;
        log.Latest = "after";
        if (log.Latest is WeakReference<Journal>) return -25;
        GC.KeepAlive(target);
        return x ^ 89;
    }

    public static int ExactArray(int x)
    {
        object[] view = new WeakReference<Item<int>>[2];
        Drain();
        if (view is WeakReference<Item<uint>>[]) return -26;
        if (view is WeakReference[]) return -27;
        var typed = (WeakReference<Item<int>>[])view;
        if (typed.Length != 2 || typed[1] != null) return -28;
        return x ^ 97;
    }

    public static int Clearing(int x)
    {
        var log = new Log<Journal> { Value = new WeakReference<Journal>(new Journal()) };
        log.Value = null;
        Drain();
        if (log.Value != null) return -29;
        return x ^ 101;
    }

    private static Keeper saved;
    private static WeakReference watch;
    private static Records records;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Build(int x)
    {
        var seed = new Seed(x);
        var early = new WeakReference<Seed>(seed);
        var late = new WeakReference<Seed>(seed, true);
        saved = new Keeper
        {
            Early = new Log<Seed> { Value = early },
            View = new WeakReference<Seed>(seed),
            Copies = new object[] { new WeakReference<Seed>(seed, true), null },
            Late = new WeakReference<Seed>[] { late }
        };
        watch = new WeakReference(late);
    }

    public static int Publish(int x)
    {
        if (x == int.MaxValue)
        {
            Drain();
            Seed.Calls = 0;
            Build(x);
        }
        return x ^ 47;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Probe(bool alive)
    {
        var early = saved.Early.Value;
        var view = (WeakReference<Seed>)saved.View;
        var copy = (WeakReference<Seed>)saved.Copies[0];
        var late = saved.Late[0];
        if (early == null || view == null || copy == null || late == null || late != watch.Target) return false;
        if (view.TryGetTarget(out var a) || a != null || early.TryGetTarget(out a) || a != null) return false;
        if (copy.TryGetTarget(out var b) != alive || late.TryGetTarget(out var c) != alive || b != c) return false;
        return alive ? b.Stamp == int.MaxValue : b == null;
    }

    public static int Rescue(int x)
    {
        if (x == 0)
        {
            Drain();
            if (Seed.Calls != 1 || Seed.Seen != int.MaxValue || !Probe(true)) return -10;
            Drain();
            if (Seed.Calls != 1 || !Probe(true)) return -11;
            Seed.Held = null;
        }
        return x ^ 53;
    }

    public static int Finish(int x)
    {
        if (x == 0)
        {
            Drain();
            if (Seed.Calls != 2 || !Probe(true)) return -12;
            Drain();
            if (!Probe(false)) return -13;
            saved = null;
        }
        return x ^ 59;
    }

    public static int Released(int x)
    {
        if (x == 0)
        {
            Drain();
            if (watch.IsAlive || Seed.Calls != 2) return -14;
            watch = null;
        }
        return x ^ 61;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Replace(Keeper holder, int x)
    {
        var seed = new Item<int>(x);
        var wrapper = new WeakReference<Item<int>>(seed);
        holder.Copies[0] = wrapper;
        watch = new WeakReference(wrapper);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Remove(Keeper holder)
    {
        var alias = (WeakReference<Item<int>>)holder.Copies[0];
        if (alias == null || watch.Target != alias || alias.TryGetTarget(out var gone) || gone != null) return false;
        holder.Copies[0] = "hello";
        if (holder.Copies[0] is WeakReference<Item<int>>) return false;
        return true;
    }

    public static int Remembered(int x)
    {
        var holder = new Keeper { Copies = new object[] { "before" } };
        Drain();
        Drain();
        Replace(holder, x);
        GC.Collect(0);
        if (!Remove(holder)) return -15;
        Drain();
        if (watch.IsAlive) return -16;
        watch = null;
        GC.KeepAlive(holder);
        return x ^ 67;
    }

    public static int Covariant(int x)
    {
        var value = new Item<int>(x);
        var wrapper = new WeakReference<Item<int>>(value);
        var cells = new WeakReference<Item<int>>[1];
        object[] view = cells;
        view[0] = wrapper;
        Drain();
        if (view[0] != wrapper || cells[0] != wrapper || !cells[0].TryGetTarget(out var item) || item != value)
            return -17;
        view[0] = null;
        if (cells[0] != null) return -18;
        GC.KeepAlive(value);
        return x ^ 71;
    }

    public static int Ordinary(int x)
    {
        var value = new Item<int>(x);
        var weak = new WeakReference(value);
        var cells = new WeakReference[] { weak, null };
        Drain();
        if (cells.Length != 2 || cells[0].Target != value || cells[1] != null) return -19;
        cells[1] = cells[0];
        cells[0] = null;
        if (cells[1] != weak) return -20;
        GC.KeepAlive(value);
        return x ^ 73;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    internal static object[] Prepare(int x)
    {
        var wrapper = new WeakReference<Item<int>>(new Item<int>(x));
        records = new Records { Slots = new WeakReference<Item<int>>[] { wrapper } };
        watch = new WeakReference(wrapper);
        return records.Slots;
    }

    public static int Unchanged(int x)
    {
        // The table calls this entry immediately after each failing method.
        // Missing state also fails: the exception must preserve earlier effects.
        if (records == null || watch == null) return -30;
        Drain();
        var old = records.Slots[0];
        if (old == null || watch.Target != old || old.TryGetTarget(out var gone) || gone != null) return -21;
        return x ^ 79;
    }
}

public static class WrongContainers
{
    public static int WrongCast(int x)
    {
        var view = WeakContainers.Prepare(x);
        GC.Collect();
        return ((WeakReference<Item<uint>>[])view).Length;
    }

    public static int Negative(int x)
    {
        var view = WeakContainers.Prepare(x);
        view[~view.Length] = new WeakReference(new Journal());
        return x;
    }

    public static int Different(int x)
    {
        var view = WeakContainers.Prepare(x);
        view[0] = new WeakReference<Item<uint>>(new Item<uint>(x));
        return x;
    }

    public static int Untyped(int x)
    {
        var view = WeakContainers.Prepare(x);
        view[0] = new WeakReference(new Item<int>(x));
        return x;
    }

    public static int Foreign(int x)
    {
        var view = WeakContainers.Prepare(x);
        view[0] = new Item<int>(x);
        return x;
    }

    public static int Bounds(int x)
    {
        var view = WeakContainers.Prepare(x);
        view[1] = new WeakReference(new Item<int>(x));
        return x;
    }
}
