using System;
using System.Collections.Concurrent;
using System.Collections.Frozen;
using System.Collections.Generic;
using System.Collections.ObjectModel;

public static class MapViews32Cases
{
    public static int LiveWrapper(int x)
    {
        var source = new Dictionary<int,int> { [9] = x, [2] = 7 };
        var map = new ReadOnlyDictionary<int,int>(source);
        var keys = map.Keys;
        var values = map.Values;
        source.Remove(9);
        source[3] = x + 4;
        int n = keys.Count + values.Count + map.Count + map[3] + (map.ContainsKey(9) ? 1 : 0);
        if (map.TryGetValue(2, out int y)) n += y;
        if (!map.TryGetValue(9, out y)) n += y;
        int[] copy = new int[5];
        keys.CopyTo(copy, 1);
        values.CopyTo(copy, 3);
        return n + copy[1] * 9 + copy[4] + (keys.Contains(3) ? 4 : 0);
    }

    public static int WrappedIteration(int x)
    {
        var source = new SortedDictionary<int,int> { [3] = 99, [-3] = x, [2] = 7 };
        var map = new ReadOnlyDictionary<int,int>(source);
        int n = 0;
        foreach (var pair in map) n = n * 3 + pair.Key + pair.Value;
        foreach (int key in map.Keys) n = n * 5 + key;
        foreach (int value in map.Values) n = n * 7 + value;
        return n;
    }

    public static int EmptyWrapper(int x)
    {
        var a = ReadOnlyDictionary<int,int>.Empty;
        var b = ReadOnlyDictionary<int,int>.Empty;
        int n = a.Count + b.Keys.Count + b.Values.Count + (a == b ? 2 : 0);
        try { n += b[3]; } catch (KeyNotFoundException) { n += 4; }
        try { new ReadOnlyDictionary<int,int>(null); } catch (ArgumentNullException) { n += 8; }
        return n + x;
    }

    public static int ReadOnlyInterface(int x)
    {
        var m = new OrderedDictionary<int,int> { [7] = x, [3] = 8 };
        var r = new ReadOnlyDictionary<int,int>(m);
        IDictionary<int,int> d = r;
        IReadOnlyDictionary<int,int> v = r;
        int n = d[7] + (v.ContainsKey(7) ? 4 : 0);
        try { d.Add(9, x); } catch (NotSupportedException) { n += 8; }
        try { d[7] = 1; } catch (NotSupportedException) { n += 16; }
        try { d.Remove(7); } catch (NotSupportedException) { n += 32; }
        return n + r.Count;
    }

    public static int GenericViews(int x)
    {
        var raw = new Dictionary<int,int> { [4] = x, [1] = 3 };
        IDictionary<int,int> d = raw;
        ICollection<int> keys = d.Keys;
        ICollection<int> values = d.Values;
        raw.Add(3, 7);
        int n = keys.Count + values.Count + (keys.Contains(4) ? 1 : 0) + (values.IsReadOnly ? 4 : 0);
        int[] output = new int[4];
        values.CopyTo(output, 1);
        foreach (int i in keys) n = n * 3 + i;
        try { keys.Add(4); } catch (NotSupportedException) { n += 8; }
        try { values.Clear(); } catch (NotSupportedException) { n += 16; }
        try { values.Remove(7); } catch (NotSupportedException) { n += 32; }
        return n + output[1];
    }

    public static int ReadOnlyKeys(int x)
    {
        IReadOnlyDictionary<int,int> d = new SortedDictionary<int,int> { [4] = x, [1] = 3 };
        int n = 0;
        foreach (var k in d.Keys) n += k;
        foreach (var v in d.Values) n = n * 3 + v;
        return n;
    }

    public static int ConcurrentBasic(int x)
    {
        var c = new ConcurrentDictionary<int,int>();
        int n = c.IsEmpty ? 1 : 0;
        if (c.TryAdd(1, x)) n += 2;
        if (c.TryAdd(1, 2)) n += 4;
        c[2] = x + 1;
        n += c.Count + c[1] + (c.ContainsKey(1) ? 8 : 0);
        if (c.TryUpdate(1, 7, x)) n += 16;
        if (c.TryGetValue(1, out int a)) n += a;
        if (c.TryRemove(2, out int b)) n += b;
        if (c.TryRemove(new KeyValuePair<int,int>(1, x + 7))) n += 32;
        c.Clear();
        return n + (c.IsEmpty ? 64 : 0);
    }

    public static int ConcurrentCopy(int x)
    {
        var source = new Dictionary<int,int> { [7] = x, [1] = 7 };
        var a = new ConcurrentDictionary<int,int>(source);
        var b = new ConcurrentDictionary<int,int>(source, a.Comparer);
        var c = new ConcurrentDictionary<int,int>(3, source, EqualityComparer<int>.Default);
        source[7] = -9;
        a[7] = 35;
        return a[7] + b[7] + c[7] + b.Count * 3 + c.GetOrAdd(1, x);
    }

    public static int ConcurrentViews(int x)
    {
        var c = new ConcurrentDictionary<int,int>(2, 12);
        c[2] = x;
        c[3] = 17;
        var keys = c.Keys;
        var values = c.Values;
        var snapshot = c.ToArray();
        c.Clear();
        c[11] = -7;
        int n = keys.Count + values.Count + (keys.Contains(11) ? 1 : 0) + (values.Contains(x) ? 2 : 0);
        foreach (int k in keys) n += k;
        foreach (int v in values) n += v;
        for (int i = 0; i < snapshot.Length; ++i) n += snapshot[i].Key + snapshot[i].Value;
        return n;
    }

    public static int ConcurrentIteration(int x)
    {
        var a = new ConcurrentDictionary<int,int>(EqualityComparer<int>.Default);
        var b = new ConcurrentDictionary<int,int>(2, 7, a.Comparer);
        b[7] = x;
        b[2] = 8;
        b[4] = 2;
        int n = 0;
        foreach (var pair in b) n += pair.Key * 3 + pair.Value;
        return n + b.Comparer.GetHashCode(x);
    }

    private static int AddKey(int k) => k * 17;
    private static int Update(int k, int v) => k + v;
    private static int Fail(int k) => throw new InvalidOperationException();

    public static int Factories(int x)
    {
        var d = new ConcurrentDictionary<int,int>();
        int a = d.GetOrAdd(4, AddKey);
        int b = d.GetOrAdd(4, Fail);
        int c = d.GetOrAdd(2, Update, x);
        int e = d.AddOrUpdate(2, x, Update);
        int f = d.AddOrUpdate(5, AddKey, Update);
        int g = d.AddOrUpdate(4, Fail, Update);
        return a + b + c + e + f + g + d.Count + d[4];
    }

    public static int FactoryThrows(int x)
    {
        var d = new ConcurrentDictionary<int,int>();
        int n = x;
        try { d.GetOrAdd(2, Fail); } catch (InvalidOperationException) { n += 1; }
        try { d.AddOrUpdate(2, Fail, Update); } catch (InvalidOperationException) { n += 2; }
        d[2] = 9;
        try { d.GetOrAdd(2, (Func<int,int>)null); } catch (ArgumentNullException) { n += 4; }
        try { d.AddOrUpdate(2, 5, null); } catch (ArgumentNullException) { n += 8; }
        return n + d[2] + d.Count;
    }

    public static int ConstructorEdges(int x)
    {
        int n = x;
        try { new ConcurrentDictionary<int,int>(0, 2); } catch (ArgumentOutOfRangeException) { n += 1; }
        try { new ConcurrentDictionary<int,int>(1, -1); } catch (ArgumentOutOfRangeException) { n += 2; }
        try { new ConcurrentDictionary<int,int>(-2, 1); } catch (ArgumentOutOfRangeException) { n += 4; }
        var d = new ConcurrentDictionary<int,int>(-1, 1);
        try { n += d[10]; } catch (KeyNotFoundException) { n += 8; }
        var pairs = new[] { KeyValuePair.Create(4, 1), KeyValuePair.Create(4, 2) };
        try { new ConcurrentDictionary<int,int>(pairs); } catch (ArgumentException) { n += 16; }
        try { new ConcurrentDictionary<int,int>((IEnumerable<KeyValuePair<int,int>>)null); }
        catch (ArgumentNullException) { n += 32; }
        return n;
    }

    public static int CursorState(int x)
    {
        var d = new SortedDictionary<int,int> { [1] = x, [2] = 9 };
        var r = new ReadOnlyDictionary<int,int>(d);
        using var iterator = r.GetEnumerator();
        iterator.MoveNext();
        var alias = iterator;
        alias.MoveNext();
        int result = iterator.Current.Value;
        d[5] = 2;
        try { iterator.MoveNext(); } catch (InvalidOperationException) { result += 10; }
        return result + x;
    }

    public static int ConcurrentInterface(int x)
    {
        var source = new ConcurrentDictionary<int,int>();
        IDictionary<int,int> d = source;
        d[1] = x + 1;
        var before = d.Keys;
        d.Add(3, x);
        var after = d.Values;
        source[1] = 100;
        int n = before.Count + after.Count + (before.Contains(3) ? 1 : 0) + (after.Contains(x + 1) ? 4 : 0);
        if (d.Remove(1)) n += 10;
        return n + source[3];
    }

    public static int UpdateMatches(int x)
    {
        var d = new ConcurrentDictionary<int,int>();
        d.TryAdd(1, x);
        int n = d.TryUpdate(1, 4, x + 1) ? 1 : 0;
        if (d.TryRemove(KeyValuePair.Create(1, x + 1))) n += 2;
        if (d.TryRemove(KeyValuePair.Create(1, x))) n += 4;
        if (!d.TryRemove(1, out int result)) n += result;
        if (d.TryUpdate(1, 17, x)) n += 8;
        n += d.GetOrAdd(7, x) + d.GetOrAdd(7, 8);
        n += d.AddOrUpdate(2, x, Update);
        return n + d.Count;
    }

    public static int WrapperCopies(int x)
    {
        var d = new SortedDictionary<int,int> { [3] = x, [1] = 17 };
        var a = new ReadOnlyDictionary<int,int>(d);
        var b = new ReadOnlyDictionary<int,int>(a);
        var c = new OrderedDictionary<int,int>(b);
        d[3] = x + 1;
        GC.Collect();
        return b[3] + c[3] + c.GetAt(0).Key + (b.Keys == b.Keys ? 4 : 0);
    }

    public static int FrozenSetView(int x)
    {
        int[] data = { 9, 7, 2, 7 };
        var s = data.ToFrozenSet();
        int n = s.Count + (s.Contains(2) ? 10 : 0);
        data[0] = 4;
        if (s.TryGetValue(9, out int stored)) n += stored;
        if (!s.TryGetValue(4, out stored)) n += stored;
        int[] copy = new int[5];
        s.CopyTo(copy, 1);
        foreach (var v in s) n = n * 3 + v;
        return n + copy[1] * 5 + copy[3] + s.Comparer.GetHashCode(x);
    }

    public static int FrozenSetSpans(int x)
    {
        int[] data = { 4, x, 7, x };
        var a = FrozenSet.Create<int>(data.AsSpan());
        var b = FrozenSet.Create<int>(EqualityComparer<int>.Default, data.AsSpan(1, 3));
        var output = new int[5];
        a.CopyTo(output.AsSpan(1));
        return a.Count + b.Count + output[1] + output[2] + output[3] + (b.Contains(x) ? 4 : 0);
    }

    public static int FrozenSetRelations(int x)
    {
        var a = new int[] { 7, 9, 3 }.ToFrozenSet();
        var b = new int[] { 3, 7 }.ToFrozenSet();
        int n = 0;
        if (a.IsSupersetOf(b)) n += 1;
        if (b.IsProperSubsetOf(a)) n += 2;
        if (a.IsProperSupersetOf(new int[] { 9, 9, 3 })) n += 4;
        if (a.IsSubsetOf(new int[] { 3, 9, 7, 11 })) n += 8;
        if (a.SetEquals(new int[] { 9, 7, 3, 7 })) n += 16;
        if (b.Overlaps(new int[] { x, 7 })) n += 32;
        if (FrozenSet<int>.Empty.SetEquals(new int[0])) n += 64;
        return n + x;
    }

    public static int FrozenPairs(int x)
    {
        var pairs = new[] { KeyValuePair.Create(3, x), KeyValuePair.Create(9, 17), KeyValuePair.Create(3, x + 4) };
        var d = pairs.ToFrozenDictionary();
        ref readonly int item = ref d[3];
        int n = d.Count + (d.ContainsKey(9) ? 2 : 0);
        if (d.TryGetValue(3, out int v)) n += v;
        if (!d.TryGetValue(99, out v)) n += v;
        GC.Collect();
        var copy = new KeyValuePair<int,int>[3];
        d.CopyTo(copy, 1);
        foreach (var p in d) n += p.Key * 3 + p.Value;
        return n + item + copy[1].Value + copy[2].Value + d.Comparer.GetHashCode(8);
    }

    private static int Scale(int k) => k * 3;

    public static int FrozenSelectors(int x)
    {
        int[] data = { 1, 2, 5 };
        var a = data.ToFrozenDictionary(Scale);
        var b = data.ToFrozenDictionary(Scale, AddKey);
        data[0] = 4;
        return a[3] + b[6] + b[15] + x;
    }

    public static int FrozenExceptions(int x)
    {
        int n = x;
        var empty = FrozenDictionary<int, int>.Empty;
        try { n += empty[0]; } catch (KeyNotFoundException) { n += 1; }
        try { new int[] { 3, 3 }.ToFrozenDictionary(Scale); } catch (ArgumentException) { n += 2; }
        var s = new int[] { 8, 9 }.ToFrozenSet();
        try { s.CopyTo(new int[1].AsSpan()); } catch (ArgumentException) { n += 4; }
        try { s.IsSubsetOf(null); } catch (ArgumentNullException) { n += 8; }
        return n;
    }

    public static int FrozenIdentity(int x)
    {
        var s = new HashSet<int> { x, 2, 3 };
        var a = s.ToFrozenSet(EqualityComparer<int>.Default);
        var b = a.ToFrozenSet();
        s.Clear();
        var zero = s.ToFrozenSet();
        return a.Count + (a == b ? 1 : 0) + (zero == FrozenSet<int>.Empty ? 2 : 0) + (a.Contains(x) ? 4 : 0);
    }

    public static int FrozenSource(int x)
    {
        var original = new Dictionary<int,int> { [17] = x, [4] = x + 11 };
        var snapshot = original.ToFrozenDictionary();
        original.Clear();
        var again = snapshot.ToFrozenDictionary();
        var copy = new Dictionary<int,int>(snapshot);
        GC.Collect();
        return snapshot.Count + snapshot[4] + copy[17] + (snapshot == again ? 8 : 0);
    }

    public static int MissingFrozen(int x)
    {
        var original = new Dictionary<int,int> { [17] = x };
        var snapshot = original.ToFrozenDictionary();
        int n = 0;
        if (!snapshot.TryGetValue(16, out int b)) n += b;
        try { n += snapshot[4]; } catch (KeyNotFoundException) { n += 1; }
        try { snapshot.CopyTo(new KeyValuePair<int,int>[0], 0); } catch (ArgumentException) { n += 2; }
        try { snapshot.CopyTo(null, 0); } catch (ArgumentNullException) { n += 4; }
        return n + x;
    }

    public static int SetEdges(int x)
    {
        var s = FrozenSet<int>.Empty;
        int n = 0;
        if (s.IsProperSubsetOf(new[] { x, x })) n += 1;
        if (s.IsProperSupersetOf(Array.Empty<int>())) n += 2;
        if (!s.Overlaps(s)) n += 4;
        if (s.IsSubsetOf(s) && s.IsSupersetOf(s)) n += 8;
        if (!s.TryGetValue(x, out int result)) n += result;
        return n + x;
    }

    public static int ConcurrentSnapshotSum(int x)
    {
        var d = new ConcurrentDictionary<int,int>(3, 4);
        for (int i = 0; i < 30; i++) d.TryAdd(i, x + i);
        int n = 0;
        foreach (var pair in d.ToArray()) n += pair.Key + pair.Value;
        foreach (var key in d.Keys) n += key;
        foreach (var value in d.Values) n += value;
        return n + d.Count;
    }

    public static int IteratorAlias(int x)
    {
        var original = new Dictionary<int,int> { [1] = x, [2] = 7 };
        var view = new ReadOnlyDictionary<int,int>(original);
        var it = view.Keys.GetEnumerator();
        var other = it;
        it.MoveNext();
        other.MoveNext();
        int n = it.Current;
        original[4] = x + 1;
        try { it.MoveNext(); } catch (InvalidOperationException) { n += 64; }
        it.Dispose();
        return n + x;
    }

    public static int ConcurrentDelegates(int x)
    {
        var d = new ConcurrentDictionary<int,int>(1, 3);
        var first = d.GetOrAdd(7, Update, x);
        int n = d.GetOrAdd(7, Update, x + 1);
        if (d.TryGetValue(7, out int value)) n += first + value;
        var set = d.ToFrozenDictionary();
        d[7] = x ^ 5;
        return n + set[7] + d[7];
    }

    public static int EmptySources(int x)
    {
        var a = FrozenSet.Create<int>(ReadOnlySpan<int>.Empty);
        var pairs = new KeyValuePair<int,int>[0];
        var b = pairs.ToFrozenDictionary();
        return x + (a == FrozenSet<int>.Empty ? 1 : 0) + (b == FrozenDictionary<int,int>.Empty ? 2 : 0);
    }

    public static int ReadonlyCopies(int x)
    {
        var s = new SortedDictionary<int,int> { [9] = 42, [2] = x };
        IReadOnlyDictionary<int,int> a = new ReadOnlyDictionary<int,int>(s);
        var b = new OrderedDictionary<int,int>(a);
        s.Clear();
        var first = b.GetAt(0);
        return a.ContainsKey(2) ? 100 : first.Key + first.Value + b.Count;
    }
}
