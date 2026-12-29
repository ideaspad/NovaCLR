using System;
using System.Runtime;
using System.Runtime.CompilerServices;
using Table = System.Runtime.CompilerServices.ConditionalWeakTable<object, object>;
using Arrays = System.Runtime.CompilerServices.ConditionalWeakTable<int[], int[]>;

public static class Roots32Cases
{
    public static int WeakObject(int x)
    {
        var a = new int[1];
        a[0] = x;
        var w = new WeakReference(a);
        var track = new WeakReference(null, true);
        int result = 0;
        GC.Collect();
        if (w.IsAlive && w.Target == a && !w.TrackResurrection) result ^= 1;
        if (!track.IsAlive && track.Target == null && track.TrackResurrection) result ^= 2;
        track.Target = w.Target;
        w.Target = null;
        if (!w.IsAlive && track.Target == a) result ^= 4;
        if (GC.GetGeneration(track) == GC.GetGeneration(a)) result ^= 8;
        return result ^ ((int[])track.Target)[0];
    }

    public static int WeakArray(int x)
    {
        int[] data = new int[2];
        data[0] = x;
        var w = new WeakReference<int[]>(data, x < 0);
        GC.Collect();
        if (!w.TryGetTarget(out int[] first) || first != data) return -1;
        w.SetTarget(null);
        if (w.TryGetTarget(out first) || first != null) return -2;
        w.SetTarget(data);
        return w.TryGetTarget(out first) ? first[0] ^ 15 : -3;
    }

    public static int TableOperations(int x)
    {
        object k = new object();
        object v = new object();
        object second = new object();
        var table = new Table();
        table.Add(k, v);
        if (table.TryAdd(k, second)) return -1;
        try { table.Add(k, second); } catch (ArgumentException) { x ^= 1; }
        if (table.TryGetValue(k, out object found) && found == v) x ^= 2;
        if (table.GetOrAdd(k, second) == v) x ^= 4;
        table.AddOrUpdate(k, second);
        if (table.Remove(k, out found) && found == second) x ^= 8;
        if (!table.Remove(k, out found) && found == null) x ^= 16;
        if (table.GetOrAdd(k, v) == v && table.Remove(k)) x ^= 32;
        if (!table.Remove(k)) x ^= 64;
        var created = table.GetOrCreateValue(k);
        if (created != null && table.GetOrCreateValue(k) == created) x ^= 128;
        table.Clear();
        if (!table.TryGetValue(k, out found) && found == null) x ^= 256;
        return x;
    }

    public static int NullKeyAndValues(int x)
    {
        var table = new Table();
        object key = new object();
        object value = new object();
        try { table.Add(null, value); } catch (ArgumentNullException) { x ^= 1; }
        try { table.AddOrUpdate(null, value); } catch (ArgumentNullException) { x ^= 2; }
        try { table.Remove(null); } catch (ArgumentNullException) { x ^= 4; }
        try { table.TryGetValue(null, out _); } catch (ArgumentNullException) { x ^= 8; }
        if (table.TryAdd(key, null) && table.TryGetValue(key, out object found) && found == null) x ^= 16;
        if (table.GetOrAdd(key, value) == null) x ^= 32;
        if (table.Remove(key, out found) && found == null) x ^= 64;
        return x;
    }

    public static int ArraysAndGC(int x)
    {
        var table = new Arrays();
        int[] key = new int[1];
        int[] other = new int[1];
        key[0] = other[0] = 11;
        table.Add(key, new int[1]);
        table.Add(other, new int[2]);
        GC.Collect();
        if (!table.TryGetValue(key, out int[] a)) return -1;
        a[0] = x;
        int[] b = table.GetOrAdd(other, a);
        b[1] = ~x;
        if (!table.Remove(key, out int[] back) || back != a) return -2;
        return unchecked(back[0] * 31 + b[1] + b.Length);
    }

    public static int Dependency(int x)
    {
        object k = new object();
        int[] v = new int[1];
        v[0] = x;
        var h = new DependentHandle(k, v);
        var copy = h;
        GC.Collect();
        int result = h.IsAllocated && copy.Target == k && copy.Dependent == v ? 1 : 0;
        copy.Dependent = k;
        if (h.Dependent == k) result ^= 2;
        try { h.Target = v; } catch (InvalidOperationException) { result ^= 4; }
        copy.Target = null;
        if (h.Target == null && h.Dependent == null) result ^= 8;
        h.Dispose();
        if (!h.IsAllocated && copy.IsAllocated) result ^= 16;
        h.Dispose();
        return result ^ v[0];
    }

    public static int EmptyDependency(int x)
    {
        var h = new DependentHandle(null, new object());
        if (h.IsAllocated && h.Target == null && h.Dependent == null) x ^= 1;
        h.Dispose();
        try { _ = h.Target; } catch (InvalidOperationException) { x ^= 2; }
        try { _ = h.Dependent; } catch (InvalidOperationException) { x ^= 4; }
        return x;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void InstallChain(Table table, object key, WeakReference<object> observer)
    {
        object middle = new object();
        object value = new object();
        table.Add(key, middle);
        table.Add(middle, value);
        observer.SetTarget(value);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void InstallCycle(Table table, WeakReference<object> observer)
    {
        object first = new object();
        object second = new object();
        table.Add(first, second);
        table.Add(second, first);
        observer.SetTarget(first);
    }

    public static int Reachability(int x)
    {
        var table = new Table();
        var chain = new WeakReference<object>(null);
        var cycle = new WeakReference<object>(null);
        object key = new object();
        InstallChain(table, key, chain);
        InstallCycle(table, cycle);
        GC.Collect();
        if (chain.TryGetTarget(out object alive) && alive != null) x ^= 1;
        if (!cycle.TryGetTarget(out object gone) && gone == null) x ^= 2;
        if (table.TryGetValue(key, out object middle) &&
            table.TryGetValue(middle, out object value) && value == alive) x ^= 4;
        return x;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void InstallEntry(Table table, object key, WeakReference<object> observer)
    {
        object value = new object();
        table.Add(key, value);
        observer.SetTarget(value);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void ExpireOwner(object key, WeakReference<object> observer)
    {
        var table = new Table();
        InstallEntry(table, key, observer);
        GC.KeepAlive(table);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Gone(WeakReference<object> observer) =>
        !observer.TryGetTarget(out object v) && v == null;

    private static bool EventuallyGone(WeakReference<object> observer)
    {
        // Table cleanup can itself be finalized. Observe eventual loss without
        // depending on a specific generation, number of collections, or schedule.
        for (int i = 0; i < 8; ++i)
        {
            GC.Collect();
            GC.WaitForPendingFinalizers();
            if (Gone(observer)) return true;
        }
        return false;
    }

    public static int RemoveReleasesValue(int x)
    {
        object key = new object();
        var observer = new WeakReference<object>(null, false);
        var table = new Table();
        InstallEntry(table, key, observer);
        if (table.Remove(key)) x ^= 1;
        if (EventuallyGone(observer)) x ^= 2;
        InstallEntry(table, key, observer);
        table.Clear();
        if (!table.TryGetValue(key, out _) && EventuallyGone(observer)) x ^= 4;
        GC.KeepAlive(table);
        GC.KeepAlive(key);
        return x;
    }

    public static int ExpiredTable(int x)
    {
        object key = new object();
        var observer = new WeakReference<object>(null);
        ExpireOwner(key, observer);
        if (EventuallyGone(observer)) x ^= 31;
        GC.KeepAlive(key);
        return x;
    }

    public static int UsingDependent(int x)
    {
        int[] key = new int[1];
        key[0] = x;
        using var h = new DependentHandle(key, new int[2]);
        ((int[])h.Dependent)[0] = ~x;
        GC.Collect();
        if (h.IsAllocated && h.Target == key) x ^= 1;
        return unchecked(x + ((int[])h.Dependent)[0] * 17);
    }
}
