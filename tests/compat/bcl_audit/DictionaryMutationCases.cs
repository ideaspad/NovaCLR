using System;
using System.Collections.Generic;

public static class DictionaryMutationCases
{
    private sealed class Holder
    {
        public string Tag;
        public int Checksum;
    }

    private static int HashText(string s)
    {
        int h = s.Length;
        for (int i = 0; i < s.Length; i++)
            h = unchecked(h * 31 + s[i]);
        return h;
    }

    public static int ConstructorsAndCapacity(int x)
    {
        var a = new Dictionary<int, int>();
        var b = new Dictionary<int, int>(0);
        var c = new Dictionary<int, int>(1);
        var d = new Dictionary<int, int>(4);
        var e = new Dictionary<int, int>(10);
        var f = new Dictionary<int, int>(100);
        var g = new Dictionary<int, int>((IEqualityComparer<int>)null);
        var h = new Dictionary<int, int>(EqualityComparer<int>.Default);
        var k = new Dictionary<int, int>(17, EqualityComparer<int>.Default);
        if (a.Capacity != 0 || b.Capacity != 0 || c.Capacity != 3 || d.Capacity != 7) return -101;
        if (e.Capacity != 11 || f.Capacity != 107 || g.Capacity != 0 || h.Capacity != 0 || k.Capacity != 17) return -102;
        if (!object.ReferenceEquals(a.Comparer, EqualityComparer<int>.Default)) return -103;
        if (!object.ReferenceEquals(k.Comparer, EqualityComparer<int>.Default)) return -104;
        if (a.Count != 0 || k.Count != 0) return -105;
        a.Add(x, ~x);
        if (a.Capacity != 3 || a.Count != 1) return -106;
        return unchecked(a[x] ^ c.Capacity ^ d.Capacity ^ e.Capacity ^ f.Capacity ^ k.Capacity);
    }

    public static int LargePrimeTable(int x)
    {
        var a = new Dictionary<int, int>(1000);
        var b = new Dictionary<int, int>(10000);
        var c = new Dictionary<int, int>(100000);
        a.Add(x, 11);
        b.Add(~x, 22);
        c.Add(x ^ 7, 33);
        return unchecked(a.Capacity * 3 + b.Capacity * 5 + c.Capacity * 7 + a[x] + b[~x] + c[x ^ 7]);
    }

    public static int AddTryAddOverwrite(int x)
    {
        var map = new Dictionary<int, int>();
        map.Add(x, 10);
        if (map.TryAdd(x, 99) || map[x] != 10 || map.Count != 1) return -110;
        if (!map.TryAdd(~x, 20) || map.Count != 2) return -111;
        var e = map.GetEnumerator();
        if (!e.MoveNext()) return -112;
        // Overwriting an existing key via indexer must NOT increment _version!
        map[x] = 30;
        map[~x] = 40;
        if (!e.MoveNext() || e.Current.Value != 40 || e.MoveNext()) return -113;
        // Inserting a brand-new key via indexer MUST increment _version!
        map[x ^ 0x55] = 50;
        if (map.Count != 3 || map[x] != 30 || map[~x] != 40 || map[x ^ 0x55] != 50) return -114;
        try
        {
            e.MoveNext();
            return -115;
        }
        catch (InvalidOperationException)
        {
            return unchecked(map[x] * 7 + map[~x] * 13 + map[x ^ 0x55] * 19 + map.Count);
        }
    }

    public static int CollisionChainsAndRemove(int x)
    {
        // Capacity 7: keys 0, 7, 14, 21, 28, 35 all land in bucket 0 via FastMod!
        var map = new Dictionary<int, int>(7);
        if (map.Capacity != 7) return -120;
        for (int i = 0; i < 6; i++)
            map.Add(i * 7, unchecked(x + i * 11));
        if (map.Count != 6 || map.Capacity != 7) return -121;
        // Remove head (35), middle (14), tail (0), and missing (42)
        int removedVal = 777;
        if (map.Remove(42, out removedVal) || removedVal != 0) return -122;
        if (map.Remove(42)) return -123;
        if (!map.Remove(35, out int vHead) || vHead != unchecked(x + 55)) return -124;
        if (!map.Remove(14, out int vMid) || vMid != unchecked(x + 22)) return -125;
        if (!map.Remove(0)) return -126;
        if (map.Count != 3 || map.ContainsKey(35) || map.ContainsKey(14) || map.ContainsKey(0)) return -127;
        if (map[7] != unchecked(x + 11) || map[21] != unchecked(x + 33) || map[28] != unchecked(x + 44)) return -128;
        // Verify aliasing key and out value in Remove(k, out k)
        int alias = 21;
        if (!map.Remove(alias, out alias) || alias != unchecked(x + 33)) return -129;
        if (map.Count != 2) return -130;
        return unchecked(vHead ^ (vMid * 3) ^ alias ^ map[7] ^ map[28]);
    }

    public static int FreeListLifoAndResize(int x)
    {
        var map = new Dictionary<int, int>(7);
        for (int i = 0; i < 5; i++) map.Add(i + 1, (i + 1) * 10);
        // Slots: 0->(1,10), 1->(2,20), 2->(3,30), 3->(4,40), 4->(5,50)
        // Remove 2 (slot 1), then 4 (slot 3): LIFO free-list is 3 -> 1 -> -1
        map.Remove(2);
        map.Remove(4);
        // Next two adds must fill slot 3 then slot 1 in LIFO order
        map.Add(100, x);
        map.Add(200, ~x);
        int order = 0;
        foreach (var kv in map)
            order = unchecked(order * 31 + kv.Key * 7 + kv.Value);
        // Remove slot 2 (key 3), then trigger EnsureCapacity(17) with a live free-slot hole!
        map.Remove(3);
        int cap = map.EnsureCapacity(17);
        if (cap != 17 || map.Capacity != 17 || map.Count != 4) return -135;
        // Adding a key now MUST reuse preserved free slot 2 (index 2)!
        map.Add(300, x ^ 0x33);
        foreach (var kv in map)
            order = unchecked(order * 17 + kv.Key + kv.Value);
        // Expand automatically via Resize() past 17 -> 37
        for (int i = 0; i < 20; i++)
            map.Add(1000 + i, unchecked(x + i));
        if (map.Capacity != 37 || map.Count != 25) return -136;
        return unchecked(order ^ map.Capacity ^ map.Count ^ map[1019]);
    }

    public static int ClearAndReuse(int x)
    {
        var map = new Dictionary<int, int>();
        map.Clear(); // clearing empty dictionary
        if (map.Count != 0 || map.Capacity != 0) return -140;
        map.Add(1, x);
        map.Add(2, ~x);
        map.Add(3, 17);
        map.Add(4, 29); // triggers resize 3 -> 7
        if (map.Capacity != 7 || map.Count != 4) return -141;
        var cursor = map.GetEnumerator();
        if (!cursor.MoveNext()) return -142;
        map.Clear();
        // Clear does NOT bump _version and preserves Capacity!
        if (map.Count != 0 || map.Capacity != 7 || map.ContainsKey(1) || map.ContainsValue(17)) return -143;
        if (cursor.MoveNext()) return -144;
        if (map.Remove(1) || map.Remove(1, out int miss) || miss != 0) return -145;
        map.Add(9, x ^ 0x77);
        if (map.Count != 1 || map.Capacity != 7 || map[9] != (x ^ 0x77)) return -146;
        return unchecked(map[9] + map.Capacity * 13 + map.Count);
    }

    public static int TrimAndContainsValue(int x)
    {
        var map = new Dictionary<int, int>(37);
        if (map.ContainsValue(x)) return -150;
        for (int i = 0; i < 12; i++) map.Add(i, unchecked(x + i * 5));
        for (int i = 0; i < 9; i++) map.Remove(i);
        if (map.Count != 3 || map.Capacity != 37) return -151;
        if (map.ContainsValue(x) || !map.ContainsValue(unchecked(x + 45)) || !map.ContainsValue(unchecked(x + 55)))
            return -152;
        map.TrimExcess(7);
        if (map.Capacity != 7 || map.Count != 3) return -153;
        map.TrimExcess();
        if (map.Capacity != 3 || map.Count != 3) return -154;
        int sum = map.Capacity;
        foreach (var kv in map)
            sum = unchecked(sum * 31 + kv.Key * 7 + kv.Value);
        // TrimExcess on already-minimal dictionary is a no-op
        map.TrimExcess();
        if (map.Capacity != 3 || !map.ContainsValue(unchecked(x + 50))) return -155;
        return sum;
    }

    public static int DuplicateKeyException(int x)
    {
        var map = new Dictionary<int, int>(3);
        map.Add(x, 123);
        int code;
        try
        {
            map.Add(x, 456);
            return -160;
        }
        catch (ArgumentException e)
        {
            code = unchecked(e.HResult ^ HashText(e.Message));
        }
        // Recovery: map is untouched and still usable
        if (map.Count != 1 || map[x] != 123) return -161;
        map.Add(~x, 789);
        return unchecked(code ^ map[~x] ^ map.Count);
    }

    public static int NegativeCapacityExceptions(int x)
    {
        int acc = x;
        try
        {
            _ = new Dictionary<int, int>(-1);
            return -170;
        }
        catch (ArgumentOutOfRangeException e)
        {
            if (e.ParamName != "capacity") return -171;
            acc = unchecked(acc ^ e.HResult ^ HashText(e.Message));
        }
        try
        {
            _ = new Dictionary<int, int>(int.MinValue, EqualityComparer<int>.Default);
            return -172;
        }
        catch (ArgumentOutOfRangeException e)
        {
            if (e.ParamName != "capacity") return -173;
            acc = unchecked(acc * 3 + HashText(e.Message));
        }
        var map = new Dictionary<int, int>(3);
        map.Add(1, x);
        map.Add(2, ~x);
        try
        {
            map.EnsureCapacity(-5);
            return -174;
        }
        catch (ArgumentOutOfRangeException e)
        {
            if (e.ParamName != "capacity") return -175;
            acc = unchecked(acc ^ HashText(e.Message));
        }
        try
        {
            map.TrimExcess(1); // < Count (2)
            return -176;
        }
        catch (ArgumentOutOfRangeException e)
        {
            if (e.ParamName != "capacity") return -177;
            acc = unchecked(acc ^ e.HResult);
        }
        // Recovery
        map.Add(3, 42);
        return unchecked(acc + map.Count + map[3]);
    }

    public static int MissingKeyAndNullRecovery(int x)
    {
        int acc = 0;
        var map = new Dictionary<int, int>();
        try { _ = map[x]; return -180; }
        catch (KeyNotFoundException e) { acc = unchecked(e.HResult ^ HashText(e.Message)); }

        Dictionary<int, int> nil = null;
        try { nil.Add(x, 1); return -181; } catch (NullReferenceException) { acc += 1; }
        try { _ = nil.TryAdd(x, 1); return -182; } catch (NullReferenceException) { acc += 2; }
        try { nil[x] = 1; return -183; } catch (NullReferenceException) { acc += 4; }
        try { _ = nil.Remove(x); return -184; } catch (NullReferenceException) { acc += 8; }
        try { _ = nil.Remove(x, out int _); return -185; } catch (NullReferenceException) { acc += 16; }
        try { nil.Clear(); return -186; } catch (NullReferenceException) { acc += 32; }
        try { _ = nil.Count; return -187; } catch (NullReferenceException) { acc += 64; }
        try { _ = nil.Capacity; return -188; } catch (NullReferenceException) { acc += 128; }
        try { _ = nil.EnsureCapacity(5); return -189; } catch (NullReferenceException) { acc += 256; }
        try { nil.TrimExcess(); return -190; } catch (NullReferenceException) { acc += 512; }
        try { _ = nil.ContainsValue(x); return -191; } catch (NullReferenceException) { acc += 1024; }
        map.Add(x, ~x);
        return unchecked(acc ^ map[x]);
    }

    public static int PairCollectionManaged(int x)
    {
        var map = new Dictionary<int, int>();
        ICollection<KeyValuePair<int, int>> pairs = map;
        pairs.Add(new KeyValuePair<int, int>(x, 11));
        int h = 0;
        try
        {
            pairs.Add(new KeyValuePair<int, int>(x, 22));
            return -195;
        }
        catch (ArgumentException e)
        {
            h = unchecked(e.HResult ^ HashText(e.Message));
        }
        if (!pairs.Contains(new KeyValuePair<int, int>(x, 11))) return -196;
        if (!pairs.Remove(new KeyValuePair<int, int>(x, 11)) || map.Count != 0) return -197;
        return unchecked(h ^ pairs.Count);
    }

    public static int GcRootsAndStress(int x)
    {
        var map = new Dictionary<int, int>(3);
        var holder = new Holder { Tag = "live", Checksum = x };
        var arr = new object[] { holder, "kept" };
        for (int i = 0; i < 120; i++)
        {
            map.Add(unchecked(i * 17 ^ x), unchecked(i * 31 + x));
            if (i == 20 || i == 60 || i == 100) GC.Collect();
        }
        string errMsg = null;
        try { map.Add(x, 0); }
        catch (ArgumentException e) { errMsg = e.Message; }
        GC.Collect();
        for (int i = 0; i < 80; i += 2)
            if (!map.Remove(unchecked(i * 17 ^ x))) return -201;
        GC.Collect();
        for (int i = 0; i < 40; i += 2)
            map.Add(unchecked((i + 500) * 17 ^ x), unchecked(i + 99));
        map.TrimExcess();
        GC.Collect();
        var h2 = (Holder)arr[0];
        if (h2.Tag != "live" || h2.Checksum != x || (string)arr[1] != "kept" || errMsg == null) return -202;
        return unchecked(map.Count * 13 + map.Capacity * 7 + HashText(errMsg) + map[unchecked(119 * 17 ^ x)]);
    }
}
