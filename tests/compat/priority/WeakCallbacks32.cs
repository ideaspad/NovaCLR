using System;
using System.Runtime.InteropServices;
using Table = System.Runtime.CompilerServices.ConditionalWeakTable<object, object>;
using Arrays = System.Runtime.CompilerServices.ConditionalWeakTable<int[], int[]>;

public static class WeakCallbacks32Cases
{
    private static int calls;

    private static object Identity(object key)
    {
        ++calls;
        GC.Collect();
        return key;
    }

    private static object Nothing(object key)
    {
        ++calls;
        return null;
    }

    private static object Throw(object key)
    {
        ++calls;
        throw new InvalidOperationException();
    }

    private static int[] Transform(int[] key, int delta)
    {
        ++calls;
        GC.Collect();
        return new int[] { key[0] ^ delta };
    }

    private static int[] Copy(int[] key)
    {
        ++calls;
        GC.Collect();
        return new int[] { key[0] };
    }

    public static int Factory(int x)
    {
        calls = 0;
        var t = new Table();
        var k = new object();
        var value = t.GetOrAdd(k, new Func<object, object>(Identity));
        if (value == k && t.GetOrAdd(k, new Func<object, object>(Throw)) == k) x ^= 1;
        if (t.TryGetValue(k, out object found) && found == k && calls == 1) x ^= 2;
        return x;
    }

    public static int NestedFactory(int x)
    {
        calls = 0;
        var t = new Table();
        var k = new object();
        var factory = new Table.CreateValueCallback(Identity);
        var value = t.GetValue(k, factory);
        if (value == k && t.GetValue(k, new Table.CreateValueCallback(Throw)) == k) x ^= 1;
        if (factory(k) == k && calls == 2) x ^= 2;
        return x;
    }

    public static int ArrayFactory(int x)
    {
        calls = 0;
        var t = new Arrays();
        var k = new int[] { x };
        var v = t.GetValue(k, new Arrays.CreateValueCallback(Copy));
        var cached = t.GetOrAdd(k, new Func<int[], int[]>(Copy));
        if (v != k && cached == v && calls == 1) x ^= 1;
        if (v[0] == k[0]) x ^= 2;
        return x;
    }

    public static int StatefulFactory(int x)
    {
        calls = 0;
        var t = new Arrays();
        var k = new int[] { x };
        var factory = new Func<int[], int, int[]>(Transform);
        var v = t.GetOrAdd(k, factory, 37);
        var cached = t.GetOrAdd(k, factory, 17);
        if (cached == v && calls == 1) x ^= 1;
        if (v[0] == (k[0] ^ 37)) x ^= 2;
        return x;
    }

    public static int NullValue(int x)
    {
        calls = 0;
        var t = new Table();
        var k = new object();
        if (t.GetOrAdd(k, new Func<object, object>(Nothing)) == null) x ^= 1;
        if (t.GetOrAdd(k, new Func<object, object>(Throw)) == null) x ^= 2;
        return calls == 1 ? x ^ 4 : x;
    }

    public static int Retry(int x)
    {
        calls = 0;
        var t = new Table();
        var k = new object();
        try { t.GetValue(k, new Table.CreateValueCallback(Throw)); }
        catch (InvalidOperationException) { x ^= 1; }
        if (!t.TryGetValue(k, out _)) x ^= 2;
        if (t.GetValue(k, new Table.CreateValueCallback(Identity)) == k && calls == 2) x ^= 4;
        return x;
    }

    public static int Arguments(int x)
    {
        calls = 0;
        var t = new Table();
        var k = new object();
        t.Add(k, k);
        try { t.GetValue(k, null); }
        catch (ArgumentNullException) { x ^= 1; }
        try { t.GetOrAdd(k, (Func<object, object>)null); }
        catch (ArgumentNullException) { x ^= 2; }
        try { t.GetValue(null, new Table.CreateValueCallback(Identity)); }
        catch (ArgumentNullException) { x ^= 4; }
        try { t.GetOrAdd(null, new Func<object, object>(Identity)); }
        catch (ArgumentNullException) { x ^= 8; }
        return calls == 0 ? x ^ 16 : x;
    }

    private static Table current;

    private static object Insert(object k)
    {
        current.Add(k, k);
        GC.Collect();
        return new object();
    }

    public static int Reentrant(int x)
    {
        current = new Table();
        var k = new object();
        var result = current.GetOrAdd(k, new Func<object, object>(Insert));
        if (result == k) x ^= 1;
        if (current.TryGetValue(k, out object value) && value == k) x ^= 2;
        current = null;
        return x;
    }

    private static Table shared;
    private static object persistentKey;
    private static int sequence;

    public static int RetainedTable(int x)
    {
        if (shared == null)
        {
            shared = new Table();
            persistentKey = new object();
        }
        int before = sequence++;
        GC.Collect();
        if (shared.TryGetValue(persistentKey, out object value))
        {
            if ((int)value != before) return x ^ 1;
        }
        else if (before != 0) return x ^ 2;
        shared.AddOrUpdate(persistentKey, sequence);
        return x ^ 4;
    }

    public static int BoxedHandle(int x)
    {
        var first = GCHandle.Alloc(new object());
        var second = GCHandle.Alloc(first.Target);
        object boxed = first;
        GC.Collect();
        if (first.Equals(boxed) && !second.Equals(boxed)) x ^= 1;
        var copy = (GCHandle)boxed;
        if (copy == first && copy.GetHashCode() == first.GetHashCode()) x ^= 2;
        first.Free();
        second.Free();
        if (!first.Equals(boxed) && first.Equals((object)second)) x ^= 4;
        try { _ = (GCHandle)(object)x; }
        catch (InvalidCastException) { x ^= 8; }
        return x;
    }

    public static int HandleIdentity(int x)
    {
        var h = GCHandle.Alloc(new object());
        var copy = h;
        if (copy.GetHashCode() == h.GetHashCode()) x ^= 1;
        if (!h.Equals((object)null) && !h.Equals(new object())) x ^= 2;
        h.Free();
        if (h.GetHashCode() == 0 && !h.Equals((object)null)) x ^= 4;
        return x;
    }
}
