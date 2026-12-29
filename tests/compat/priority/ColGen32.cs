using System;
using System.Collections.Generic;

public static class ColGen32Cases
{
    public static int Pair(int x)
    {
        var p = new KeyValuePair<int, int>(x, 17);
        var q = KeyValuePair.Create(9, x);
        p.Deconstruct(out int key, out int value);
        return p.Key + q.Value + p.Value * 3 + q.Key + key + value + p.ToString().Length;
    }

    public static int OrderedOperations(int x)
    {
        var d = new OrderedDictionary<int, int>();
        d.Add(7, x);
        d.Insert(0, 4, x + 1);
        d[8] = -11;
        d.SetAt(1, 55);
        d.SetAt(2, 9, 42);
        var pair = d.GetAt(2);
        int n = pair.Key + pair.Value + d.IndexOf(4) + d.IndexOf(8) + d[7];
        d.RemoveAt(1);
        return n + d.Count + (d.ContainsKey(8) ? 1 : 0) + (d.ContainsValue(42) ? 4 : 0) + d[4];
    }

    public static int OrderedTry(int x)
    {
        var d = new OrderedDictionary<int, int>(5);
        d.TryAdd(5, 13);
        bool added = d.TryAdd(8, x, out int a);
        bool duplicate = d.TryAdd(8, x + 1, out int b);
        bool missing = d.TryGetValue(1, out int c, out int i);
        int n = (added ? 1 : 0) + (duplicate ? 2 : 0) + (missing ? 4 : 0) + a + b * 5 + c + i * 10;
        if (d.TryGetValue(8, out int v, out int j)) n += v + j;
        if (d.TryGetValue(5, out v)) n += v;
        if (d.Remove(8, out v)) n += v * 3;
        if (d.Remove(5)) n += 7;
        d.Clear();
        return n + d.Count;
    }

    public static int HashTry(int x)
    {
        var d = new Dictionary<int, int>(0);
        d.Add(1, x);
        d[2] = 7;
        if (!d.TryAdd(2, -8)) d[2]++;
        int n = d[2] * 5 + (d.ContainsKey(1) ? 1 : 0) + (d.ContainsValue(x) ? 10 : 0);
        if (d.TryGetValue(1, out int a)) n += a;
        if (!d.TryGetValue(4, out int b)) n += b;
        if (d.Remove(1, out int c)) n += c;
        if (d.Remove(2)) n += 2;
        d.Clear();
        return n + d.Count;
    }

    public static int SortedOperations(int x)
    {
        var d = new SortedDictionary<int, int>();
        d.Add(3, x);
        d[-1] = 8;
        d[2] = 19;
        d[3] = x + 1;
        int n = d.Count + d[2] + (d.ContainsKey(-1) ? 1 : 0) + (d.ContainsValue(8) ? 2 : 0);
        if (d.TryGetValue(3, out int y)) n += y;
        if (d.Remove(-1)) n += 4;
        d.Clear();
        return n + d.Count;
    }

    public static int HashIteration(int x)
    {
        var d = new Dictionary<int,int> { [10] = 1, [3] = x, [6] = -4, [2] = 7 };
        d.Remove(3);
        d.Remove(10);
        d.Add(8, x);
        int n = 0;
        foreach (var item in d) n = n * 11 + item.Key + item.Value;
        foreach (int key in d.Keys) n = n * 5 + key;
        foreach (int value in d.Values) n = n * 7 + value;
        return n;
    }

    public static int SortedIteration(int x)
    {
        var d = new SortedDictionary<int,int> { [10] = 1, [-3] = x, [6] = -4, [2] = 7 };
        int n = 0;
        foreach (var item in d) n = n * 11 + item.Key + item.Value;
        foreach (int key in d.Keys) n = n * 5 + key;
        foreach (int value in d.Values) n = n * 7 + value;
        return n;
    }

    public static int OrderedIteration(int x)
    {
        var d = new OrderedDictionary<int,int> { [10] = 1, [-3] = x, [6] = -4, [2] = 7 };
        d.Remove(10);
        d.TryAdd(10, x);
        int n = 0;
        foreach (var item in d) n = n * 11 + item.Key + item.Value;
        foreach (int key in d.Keys) n = n * 5 + key;
        foreach (int value in d.Values) n = n * 7 + value;
        return n;
    }

    public static int Capacities(int x)
    {
        var a = new Dictionary<int,int>();
        var b = new OrderedDictionary<int,int>();
        int n = a.Capacity * 101 + b.Capacity;
        n = n * 101 + a.EnsureCapacity(5);
        n = n * 101 + b.EnsureCapacity(9);
        a.Add(3, x);
        b.Add(3, x);
        a.TrimExcess(4);
        b.TrimExcess(4);
        n = n * 101 + a.Capacity + b.Capacity * 10;
        a.TrimExcess();
        b.TrimExcess();
        return n * 101 + a.Capacity + b.Capacity * 10;
    }

    public static int Copies(int x)
    {
        var d = new Dictionary<int, int> { [17] = x, [0] = 4, [2] = -1 };
        var sorted = new SortedDictionary<int, int>(d);
        var ordered = new OrderedDictionary<int, int>(sorted);
        var again = new Dictionary<int, int>(ordered);
        d.Clear();
        sorted.Remove(17);
        return again[17] + sorted.Count + ordered.GetAt(0).Key * 3 + again.Count;
    }

    public static int Comparers(int x)
    {
        var a = new Dictionary<int,int>(EqualityComparer<int>.Default);
        var b = new OrderedDictionary<int,int>(a.Comparer);
        var c = new SortedDictionary<int,int>(Comparer<int>.Default);
        var d = new Dictionary<int,int>(8, b.Comparer);
        var e = new OrderedDictionary<int,int>(8, a.Comparer);
        var f = new Dictionary<int,int>(e, EqualityComparer<int>.Default);
        var g = new SortedDictionary<int,int>(d, c.Comparer);
        var h = new OrderedDictionary<int,int>(c, b.Comparer);
        return (f.Comparer.Equals(x, x) ? 1 : 0) + g.Comparer.Compare(x, 0) + h.Comparer.GetHashCode(x)
            + (a.Comparer == b.Comparer ? 4 : 0);
    }

    public static int Interfaces(int x)
    {
        var a = new Dictionary<int, int>();
        IDictionary<int, int> d = a;
        d.Add(2, x);
        d[3] = x + 1;
        IReadOnlyDictionary<int, int> r = a;
        int n = r[3] + d[2] + (r.ContainsKey(3) ? 10 : 0) + (d.ContainsKey(3) ? 2 : 0);
        if (d.TryGetValue(2, out int u)) n += u;
        if (r.TryGetValue(3, out int v)) n += v;
        return n + (d.Remove(2) ? 4 : 0);
    }

    public static int HashViews(int x)
    {
        var d = new Dictionary<int, int> { [8] = x, [2] = 11 };
        var k = new Dictionary<int,int>.KeyCollection(d);
        var v = new Dictionary<int,int>.ValueCollection(d);
        d[3] = 2;
        int[] dest = new int[7];
        k.CopyTo(dest, 1);
        v.CopyTo(dest, 4);
        return k.Count + v.Count + dest[1] * 31 + dest[4] + dest[6] + (k.Contains(2) ? 5 : 0);
    }

    public static int SortedViews(int x)
    {
        var d = new SortedDictionary<int, int> { [8] = x, [2] = 11 };
        var k = new SortedDictionary<int,int>.KeyCollection(d);
        var v = new SortedDictionary<int,int>.ValueCollection(d);
        d[3] = 2;
        int[] dest = new int[7];
        k.CopyTo(dest, 1);
        v.CopyTo(dest, 4);
        return k.Count + v.Count + dest[1] * 31 + dest[4] + dest[6] + (k.Contains(2) ? 5 : 0);
    }

    public static int OrderedViews(int x)
    {
        var d = new OrderedDictionary<int, int> { [8] = x, [2] = 11 };
        var k = d.Keys;
        var v = d.Values;
        d[3] = 2;
        int[] dest = new int[7];
        k.CopyTo(dest, 1);
        v.CopyTo(dest, 4);
        return k.Count + v.Count + dest[1] * 31 + dest[4] + dest[6] + (k.Contains(2) ? 5 : 0);
    }

    public static int MapExceptions(int x)
    {
        var a = new SortedDictionary<int,int>();
        var b = new Dictionary<int,int>();
        var c = new OrderedDictionary<int,int>();
        a.Add(1, x);
        b.Add(1, x);
        c.Add(1, x);
        int n = 0;
        try { a.Add(1, 0); } catch (ArgumentException) { n += 1; }
        try { b.Add(1, 0); } catch (ArgumentException) { n += 2; }
        try { c.Add(1, 0); } catch (ArgumentException) { n += 4; }
        try { n += a[-1]; } catch (KeyNotFoundException) { n += 8; }
        try { n += b[-1]; } catch (KeyNotFoundException) { n += 16; }
        try { n += c[-1]; } catch (KeyNotFoundException) { n += 32; }
        try { c.GetAt(1); } catch (ArgumentOutOfRangeException) { n += 64; }
        try { b.TrimExcess(0); } catch (ArgumentOutOfRangeException) { n += 128; }
        try { a.Keys.CopyTo(new int[0], 0); } catch (ArgumentException) { n += 256; }
        return n + a[1] + b[1] + c[1];
    }

    public static int ArrayConstructors(int x)
    {
        var entries = new KeyValuePair<int,int>[] {
            new KeyValuePair<int,int>(7, x), new KeyValuePair<int,int>(3, 4), new KeyValuePair<int,int>(9, 8)
        };
        var a = new Dictionary<int,int>(entries);
        var b = new OrderedDictionary<int,int>(entries, EqualityComparer<int>.Default);
        IEnumerable<KeyValuePair<int,int>> sequence = a;
        var c = new OrderedDictionary<int,int>(sequence);
        var d = new Dictionary<int,int>(entries, EqualityComparer<int>.Default);
        entries[0] = new KeyValuePair<int,int>(0, x + 17);
        return a.Count + b[7] + c.GetAt(1).Value * 5 + d[7] + entries[0].Value;
    }

    public static int SortedCopy(int x)
    {
        var d = new SortedDictionary<int,int> { [99] = 5, [-2] = 21, [3] = x };
        var copy = new KeyValuePair<int,int>[4];
        d.CopyTo(copy, 1);
        d.Clear();
        int n = copy.Length;
        for (int i = 0; i < copy.Length; ++i) n = n * 3 + copy[i].Key + copy[i].Value;
        return n;
    }

    public static int HashCursor(int x)
    {
        var d = new Dictionary<int,int> { [10] = x, [1] = 3, [7] = 17 };
        var cursor = d.GetEnumerator();
        cursor.MoveNext();
        var copy = cursor;
        d[10] = x + 1;
        d.Remove(1);
        int n = cursor.Current.Value;
        if (cursor.MoveNext()) n += cursor.Current.Value;
        if (copy.MoveNext()) n += copy.Current.Key;
        d.Clear();
        if (cursor.MoveNext()) n += 4;
        d[2] = x;
        try { cursor.MoveNext(); } catch (InvalidOperationException) { n += 8; }
        cursor.Dispose();
        return n;
    }

    public static int OrderedCursor(int x)
    {
        var d = new OrderedDictionary<int,int> { [10] = x, [1] = 3, [7] = 17 };
        var a = d.GetEnumerator();
        a.MoveNext();
        int n = a.Current.Value;
        d[1] = 9;
        try { if (a.MoveNext()) n += a.Current.Value; } catch (InvalidOperationException) { n += 1; }
        a = d.GetEnumerator();
        d.SetAt(0, 42);
        try { if (a.MoveNext()) n += a.Current.Value; } catch (InvalidOperationException) { n += 2; }
        a = d.GetEnumerator();
        d.SetAt(0, 13, 54);
        try { if (a.MoveNext()) n += a.Current.Value; } catch (InvalidOperationException) { n += 4; }
        a = d.GetEnumerator();
        d.Remove(7);
        try { a.MoveNext(); } catch (InvalidOperationException) { n += 8; }
        return n;
    }

    public static int SortedCursor(int x)
    {
        var d = new SortedDictionary<int,int> { [10] = x, [1] = 3, [7] = 17 };
        var a = d.GetEnumerator();
        int n = x;
        d[1] = 9;
        try { a.MoveNext(); } catch (InvalidOperationException) { n += 1; }
        a = d.GetEnumerator();
        d.Remove(2);
        try { a.MoveNext(); } catch (InvalidOperationException) { n += 2; }
        a = d.GetEnumerator();
        try { d.Add(1, 4); } catch (ArgumentException) { n += 4; }
        try { a.MoveNext(); } catch (InvalidOperationException) { n += 8; }
        return n;
    }

    public static int SlotReuse(int x)
    {
        var d = new Dictionary<int,int>(15);
        for (int i = 0; i < 10; ++i) d.Add(i, i + x);
        d.Remove(3);
        d.Remove(8);
        d.Remove(5);
        d[30] = 22;
        d[40] = 42;
        var keys = d.Keys;
        int[] dest = new int[12];
        keys.CopyTo(dest, 1);
        int n = dest[4] + dest[5] + dest[6] * 3 + dest[8];
        d.TrimExcess();
        d[50] = x;
        foreach (var kv in d) n = n * 11 + kv.Key + kv.Value;
        return n;
    }

    public static int Versions(int x)
    {
        var a = new Dictionary<int,int> { [1] = x };
        var i = a.Keys.GetEnumerator();
        int n = x;
        a.EnsureCapacity(19);
        try { i.MoveNext(); } catch (InvalidOperationException) { n += 1; }
        i = a.Keys.GetEnumerator();
        a.TrimExcess();
        try { i.MoveNext(); } catch (InvalidOperationException) { n += 2; }
        var b = new OrderedDictionary<int,int> { [1] = x };
        var j = b.Values.GetEnumerator();
        b.EnsureCapacity(19);
        try { j.MoveNext(); } catch (InvalidOperationException) { n += 4; }
        j = b.Values.GetEnumerator();
        b.TrimExcess();
        try { j.MoveNext(); } catch (InvalidOperationException) { n += 8; }
        return n;
    }

    public static int InvalidArgs(int x)
    {
        int n = x;
        try { new Dictionary<int,int>(-1); } catch (ArgumentOutOfRangeException) { n += 1; }
        try { new OrderedDictionary<int,int>(-1); } catch (ArgumentOutOfRangeException) { n += 2; }
        try { new SortedDictionary<int,int>((IDictionary<int,int>)null); } catch (ArgumentNullException) { n += 4; }
        try { new Dictionary<int,int>.KeyCollection(null); } catch (ArgumentNullException) { n += 8; }
        var d = new OrderedDictionary<int,int> { [7] = x, [8] = 1 };
        try { d.Insert(5, 4, 2); } catch (ArgumentOutOfRangeException) { n += 16; }
        try { d.SetAt(1, 7, 4); } catch (ArgumentException) { n += 32; }
        try { d.Keys.CopyTo(null, 0); } catch (ArgumentNullException) { n += 64; }
        try { d.Values.CopyTo(new int[2], -1); } catch (ArgumentOutOfRangeException) { n += 128; }
        return n + d[8];
    }

    public static int TrimAndMove(int x)
    {
        var d = new OrderedDictionary<int,int>(33) { [10] = x, [11] = 9, [12] = 4 };
        var cursor = d.GetEnumerator();
        cursor.MoveNext();
        d.TrimExcess(5);
        int n = cursor.Current.Value;
        try { cursor.MoveNext(); n += cursor.Current.Value; } catch (InvalidOperationException) { n += 1; }
        cursor = d.GetEnumerator();
        d.SetAt(2, 12, x + 11);
        try { cursor.MoveNext(); n += cursor.Current.Value; } catch (InvalidOperationException) { n += 2; }
        cursor = d.GetEnumerator();
        d.Clear();
        try { cursor.MoveNext(); } catch (InvalidOperationException) { n += 4; }
        return n;
    }

    public static int RepeatedCursor(int x)
    {
        var d = new Dictionary<int,int>();
        var i = d.GetEnumerator();
        int n = i.Current.Key;
        if (i.MoveNext()) n++;
        d.TryAdd(1, x);
        var j = d.GetEnumerator();
        j.MoveNext();
        j.Dispose();
        n += j.Current.Value;
        if (!j.MoveNext()) n += j.Current.Key + j.Current.Value;
        var s = new SortedDictionary<int,int>(d);
        var k = s.GetEnumerator();
        n += k.Current.Key;
        k.MoveNext();
        n += k.Current.Value;
        k.MoveNext();
        return n + k.Current.Value;
    }

    public static int EmptyTrim(int x)
    {
        var a = new Dictionary<int,int>(30);
        var b = new OrderedDictionary<int,int>(30);
        a.TrimExcess();
        b.TrimExcess();
        var c = new Dictionary<int,int>(a);
        var d = new OrderedDictionary<int,int>(b);
        return x + a.Capacity + b.Capacity * 10 + c.Capacity * 100 + d.Capacity * 1000;
    }

    public static int DuplicatePairs(int x)
    {
        var entries = new KeyValuePair<int,int>[] { new(8, 4), new(8, x) };
        int n = x;
        try { new Dictionary<int,int>(entries); } catch (ArgumentException) { n += 1; }
        try { new OrderedDictionary<int,int>(entries); } catch (ArgumentException) { n += 2; }
        try { new Dictionary<int,int>((IDictionary<int,int>)null, null); } catch (ArgumentNullException) { n += 4; }
        try { new OrderedDictionary<int,int>((IEnumerable<KeyValuePair<int,int>>)null); } catch (ArgumentNullException) { n += 8; }
        try { new SortedDictionary<int,int>().CopyTo(null, 0); } catch (ArgumentNullException) { n += 16; }
        return n;
    }

    public static int LargeGrowth(int x)
    {
        var a = new Dictionary<int,int>();
        var b = new OrderedDictionary<int,int>();
        int n = 0;
        for (int i = 0; i < 129; i++)
        {
            a.Add(i, x);
            b.Add(i, x);
            n = n * 23 + a.Capacity + b.Capacity * 3;
        }
        return n + a.EnsureCapacity(0) + b.EnsureCapacity(0);
    }

    public static int CaptureViews(int x)
    {
        var d = new Dictionary<int,int> { [3] = x, [4] = 2 };
        var k = d.Keys;
        var v = d.Values;
        int n = (d.Keys == k ? 1 : 0) + (d.Values == v ? 2 : 0);
        d.Remove(3);
        GC.Collect();
        d[9] = x + 3;
        var i = v.GetEnumerator();
        i.MoveNext();
        return n + i.Current + (k.Contains(9) ? 4 : 0);
    }
}
