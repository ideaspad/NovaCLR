using System;
using System.Collections.Generic;
using System.Collections.Immutable;

public static class SortSet32Cases
{
    private static int Scale(int key) => key * 7;
    private static int Bias(int key) => key + 17;
    private static int Zero(int key) => 0;

    public static int HashEdits(int x)
    {
        var empty = ImmutableDictionary<int,int>.Empty;
        var a = empty.Add(4, x).Add(2, 1);
        var b = a.SetItem(4, x + 1).Remove(2);
        int n = (a.Contains(KeyValuePair.Create(4, x)) ? 1 : 0) + (b.ContainsValue(1) ? 2 : 0);
        if (a.TryGetValue(2, out int z)) n += z;
        if (b.TryGetKey(4, out int actual)) n += actual;
        if (!b.TryGetKey(11, out actual)) n += actual;
        return n + a[4] + b[4] + a.Count + (b.ContainsKey(2) ? 8 : 0) + (a.Clear() == empty ? 16 : 0)
            + (empty.IsEmpty ? 32 : 0);
    }

    public static int SortedEdits(int x)
    {
        var empty = ImmutableSortedDictionary<int,int>.Empty;
        var a = empty.Add(4, x).Add(-3, 1);
        var b = a.SetItem(4, x + 1).Remove(-3);
        int n = (a.Contains(KeyValuePair.Create(4, x)) ? 1 : 0) + (b.ContainsValue(1) ? 2 : 0);
        if (a.TryGetValue(-3, out int z)) n += z;
        if (b.TryGetKey(4, out int actual)) n += actual;
        if (!b.TryGetKey(11, out actual)) n += actual;
        return n + a[4] + b[4] + a.Count + (b.ContainsKey(-3) ? 8 : 0) + (a.Clear() == empty ? 16 : 0)
            + (empty.IsEmpty ? 32 : 0);
    }

    public static int HashRange(int x)
    {
        var pairs = new[] { KeyValuePair.Create(7, x), KeyValuePair.Create(3, 9) };
        var a = ImmutableDictionary.Create<int,int>().AddRange(pairs);
        var b = a.SetItems(new Dictionary<int,int> { [7] = 4, [9] = 1 });
        var c = b.RemoveRange(new int[] { 9, 99, 3 });
        return a[7] + b[7] + c.Count + (a.Remove(12) == a ? 8 : 0) + (a.Add(7, x) == a ? 16 : 0);
    }

    public static int SortedRange(int x)
    {
        var pairs = new[] { KeyValuePair.Create(7, x), KeyValuePair.Create(3, 9) };
        var a = ImmutableSortedDictionary.Create<int,int>().AddRange(pairs);
        var b = a.SetItems(new Dictionary<int,int> { [7] = 4, [9] = 1 });
        var c = b.RemoveRange(new int[] { 9, 99, 3 });
        return a[7] + b[7] + c.Count + (a.Remove(12) == a ? 8 : 0) + (a.Add(7, x) == a ? 16 : 0);
    }

    public static int HashSnapshot(int x)
    {
        var a = ImmutableDictionary.Create<int,int>().Add(7, x);
        var b = a.ToBuilder();
        int n = b.ToImmutable() == a ? 1 : 0;
        b.Add(9, 42);
        var c = b.ToImmutable();
        n += b.ToImmutableDictionary() == c ? 2 : 0;
        b[7] = 19;
        var d = b.ToImmutable();
        b.Clear();
        return n + a[7] + c[7] + d[7] + d.Count + b.Count;
    }

    public static int SortedSnapshot(int x)
    {
        var a = ImmutableSortedDictionary.Create<int,int>().Add(7, x);
        var b = a.ToBuilder();
        int n = b.ToImmutable() == a ? 1 : 0;
        b.Add(9, 42);
        var c = b.ToImmutable();
        n += b.ToImmutableSortedDictionary() == c ? 2 : 0;
        b[7] = 19;
        var d = b.ToImmutable();
        b.Clear();
        return n + a[7] + c[7] + d[7] + d.Count + b.Count;
    }

    public static int HashBuilder(int x)
    {
        var b = ImmutableDictionary.CreateBuilder<int,int>();
        var pair = KeyValuePair.Create(7, x);
        b.Add(pair);
        b.AddRange(new Dictionary<int,int> { [3] = 1, [9] = 11 });
        int n = b[7] + (b.Contains(pair) ? 1 : 0) + (b.ContainsValue(1) ? 2 : 0);
        if (b.TryGetKey(9, out int key)) n += key;
        if (b.TryGetValue(9, out int value)) n += value;
        n += b.GetValueOrDefault(1) + b.GetValueOrDefault(11, 5);
        if (b.Remove(pair)) n += 32;
        if (b.Remove(3)) n += 64;
        b.RemoveRange(new[] { 9, 11 });
        return n + b.Count + (b.ContainsKey(7) ? 128 : 0);
    }

    public static int SortedBuilder(int x)
    {
        var b = ImmutableSortedDictionary.CreateBuilder<int,int>();
        var pair = KeyValuePair.Create(7, x);
        b.Add(pair);
        b.AddRange(new Dictionary<int,int> { [3] = 1, [9] = 11 });
        int n = b[7] + (b.Contains(pair) ? 1 : 0) + (b.ContainsValue(1) ? 2 : 0);
        if (b.TryGetKey(9, out int key)) n += key;
        if (b.TryGetValue(9, out int value)) n += value;
        n += b.GetValueOrDefault(1) + b.GetValueOrDefault(11, 5);
        if (b.Remove(pair)) n += 32;
        if (b.Remove(3)) n += 64;
        b.RemoveRange(new[] { 9, 11 });
        return n + b.Count + (b.ContainsKey(7) ? 128 : 0);
    }

    public static int KeyReferences(int x)
    {
        var a = ImmutableSortedDictionary.Create<int,int>().Add(7, x);
        var b = a.ToBuilder();
        ref readonly int p = ref a.ValueRef(7);
        ref readonly int q = ref b.ValueRef(7);
        b[7] = x + 1;
        GC.Collect();
        int n = p + q + b.ValueRef(7);
        try { n += b.ValueRef(12); } catch (KeyNotFoundException) { n += 10; }
        return n;
    }

    public static int ImmutableContract(int x)
    {
        IImmutableDictionary<int,int> a = ImmutableSortedDictionary<int,int>.Empty;
        var p = KeyValuePair.Create(4, x);
        a = a.Add(2, 9).AddRange(new[] { p });
        int n = (a.Contains(p) ? 1 : 0) + (a.Contains(2, 9) ? 2 : 0);
        var b = a.SetItem(4, 1).SetItems(new[] { KeyValuePair.Create(9, 7) });
        if (b.TryGetKey(9, out int k)) n += k;
        b = b.Remove(4).RemoveRange(new[] { 2, 3 });
        n += a.GetValueOrDefault(4) + b.GetValueOrDefault(3, 15);
        var c = b.Clear();
        return n + c.GetValueOrDefault(9);
    }

    public static int HashFactories(int x)
    {
        var pairs = new[] { KeyValuePair.Create(1, x), KeyValuePair.Create(5, 3) };
        var eq = EqualityComparer<int>.Default;
        var a = ImmutableDictionary.Create<int,int>(eq);
        var b = ImmutableDictionary.Create<int,int>(eq, eq);
        var c = ImmutableDictionary.CreateRange(pairs);
        var d = ImmutableDictionary.CreateRange(eq, pairs);
        var e = ImmutableDictionary.CreateRange(eq, eq, pairs);
        var f = pairs.ToImmutableDictionary();
        var g = pairs.ToImmutableDictionary(eq);
        var h = pairs.ToImmutableDictionary(eq, eq);
        return a.Count + b.Count + c[1] + d[1] + e[1] + f[5] + g[5] + h[5];
    }

    public static int SortedFactories(int x)
    {
        var pairs = new[] { KeyValuePair.Create(1, x), KeyValuePair.Create(5, 3) };
        var eq = EqualityComparer<int>.Default;
        var cmp = Comparer<int>.Default;
        var a = ImmutableSortedDictionary.Create<int,int>(cmp);
        var b = ImmutableSortedDictionary.Create<int,int>(cmp, eq);
        var c = ImmutableSortedDictionary.CreateRange(pairs);
        var d = ImmutableSortedDictionary.CreateRange(cmp, pairs);
        var e = ImmutableSortedDictionary.CreateRange(cmp, eq, pairs);
        var f = pairs.ToImmutableSortedDictionary();
        var g = pairs.ToImmutableSortedDictionary(cmp);
        var h = pairs.ToImmutableSortedDictionary(cmp, eq);
        return a.Count + b.Count + c[1] + d[1] + e[1] + f[5] + g[5] + h[5];
    }

    public static int Selectors(int x)
    {
        int[] source = { 1, 2, 5 };
        var eq = EqualityComparer<int>.Default;
        var cmp = Comparer<int>.Default;
        var a = source.ToImmutableDictionary(Scale);
        var b = source.ToImmutableDictionary(Scale, eq);
        var c = source.ToImmutableDictionary(Scale, Bias);
        var d = source.ToImmutableDictionary(Scale, Bias, eq);
        var e = source.ToImmutableDictionary(Scale, Bias, eq, eq);
        var f = source.ToImmutableSortedDictionary(Scale, Bias);
        var g = source.ToImmutableSortedDictionary(Scale, Bias, cmp);
        var h = source.ToImmutableSortedDictionary(Scale, Bias, cmp, eq);
        return x + a[7] + b[14] + c[35] + d[7] + e[14] + f[35] + g[7] + h[14];
    }

    public static int HashComparers(int x)
    {
        var eq = EqualityComparer<int>.Default;
        var a = ImmutableDictionary.CreateBuilder<int,int>(eq);
        var b = ImmutableDictionary.CreateBuilder<int,int>(eq, eq);
        a.KeyComparer = eq;
        b.ValueComparer = eq;
        var c = a.ToImmutable().WithComparers(eq);
        var d = b.ToImmutable().WithComparers(eq, eq);
        return a.KeyComparer.GetHashCode(x) + (b.ValueComparer.Equals(x, x) ? 1 : 0)
            + c.KeyComparer.GetHashCode(7) + d.ValueComparer.GetHashCode(8);
    }

    public static int SortedComparers(int x)
    {
        var eq = EqualityComparer<int>.Default;
        var cmp = Comparer<int>.Default;
        var a = ImmutableSortedDictionary.CreateBuilder<int,int>(cmp);
        var b = ImmutableSortedDictionary.CreateBuilder<int,int>(cmp, eq);
        a.KeyComparer = cmp;
        b.ValueComparer = eq;
        var c = a.ToImmutable().WithComparers(cmp);
        var d = b.ToImmutable().WithComparers(cmp, eq);
        return a.KeyComparer.Compare(x, 0) + (b.ValueComparer.Equals(x, x) ? 1 : 0)
            + c.KeyComparer.Compare(7, 8) + d.ValueComparer.GetHashCode(8);
    }

    public static int HashEnumeration(int x)
    {
        var a = ImmutableDictionary.Create<int,int>().Add(3, x).Add(-2, 1).Add(1, -3);
        int n = 0;
        foreach (var pair in a) n = n * 11 + pair.Key + pair.Value;
        foreach (int key in a.Keys) n = n * 13 + key;
        foreach (int value in a.Values) n = n * 17 + value;
        var b = a.ToBuilder();
        b.Add(2, x);
        foreach (var pair in b) n += pair.Key + pair.Value;
        foreach (int key in b.Keys) n += key;
        foreach (int value in b.Values) n += value;
        return n;
    }

    public static int HashCursor(int x)
    {
        var b = ImmutableDictionary.CreateBuilder<int,int>();
        b[7] = x;
        var e = b.GetEnumerator();
        int n = 0;
        try { n += e.Current.Key; } catch (InvalidOperationException) { n += 1; }
        if (e.MoveNext()) n += e.Current.Value;
        e.Reset();
        if (e.MoveNext()) n += e.Current.Key;
        e.MoveNext();
        try { n += e.Current.Key; } catch (InvalidOperationException) { n += 2; }
        e.Dispose();
        try { if (e.MoveNext()) n += 4; } catch (ObjectDisposedException) { n += 8; }
        var f = b.GetEnumerator();
        b.Add(4, 1);
        try { if (f.MoveNext()) n += 16; } catch (InvalidOperationException) { n += 32; }
        f.Dispose();
        return n;
    }

    public static int HashDuplicate(int x)
    {
        var a = ImmutableDictionary.Create<int,int>().Add(1, x);
        int n = 0;
        try { n += a.Add(1, x + 1).Count; } catch (ArgumentException) { n += 1; }
        var b = a.ToBuilder();
        b.Add(1, x);
        try { b.Add(1, x + 1); } catch (ArgumentException) { n += 2; }
        if (b.Remove(KeyValuePair.Create(1, x + 1))) n += 4;
        try { n += b[5]; } catch (KeyNotFoundException) { n += 8; }
        try { n += a[5]; } catch (KeyNotFoundException) { n += 16; }
        return n + b[1] + a[1] + (b.ToImmutable() == a ? 32 : 0);
    }

    public static int HashNulls(int x)
    {
        var a = ImmutableDictionary.Create<int,int>(null, null).Add(3, x);
        int n = 0;
        try { n += a.RemoveRange(null!).Count; } catch (ArgumentNullException) { n += 1; }
        try { n += a.AddRange(null!).Count; } catch (ArgumentNullException) { n += 2; }
        try { n += a.SetItems(null!).Count; } catch (ArgumentNullException) { n += 4; }
        var b = a.ToBuilder();
        try { b.KeyComparer = null!; } catch (ArgumentNullException) { n += 8; }
        try { b.ValueComparer = null!; } catch (ArgumentNullException) { n += 16; }
        return n + b[3];
    }

    public static int HashReuse(int x)
    {
        var a = ImmutableDictionary.Create<int,int>().Add(3, x);
        int n = (a.SetItem(3, x) == a ? 1 : 0) + (a.AddRange(a) == a ? 2 : 0);
        n += a.ToImmutableDictionary() == a ? 4 : 0;
        n += a.Clear() == a.Remove(3) ? 8 : 0;
        var b = a.ToBuilder();
        b[3] = x;
        return n + b[3] + (b.ToImmutable() == a ? 16 : 0);
    }

    public static int SortedEnumeration(int x)
    {
        var a = ImmutableSortedDictionary.Create<int,int>().Add(3, x).Add(-2, 1).Add(1, -3);
        int n = 0;
        foreach (var pair in a) n = n * 11 + pair.Key + pair.Value;
        foreach (int key in a.Keys) n = n * 13 + key;
        foreach (int value in a.Values) n = n * 17 + value;
        var b = a.ToBuilder();
        b.Add(2, x);
        foreach (var pair in b) n += pair.Key + pair.Value;
        foreach (int key in b.Keys) n += key;
        foreach (int value in b.Values) n += value;
        return n;
    }

    public static int SortedCursor(int x)
    {
        var b = ImmutableSortedDictionary.CreateBuilder<int,int>();
        b[7] = x;
        var e = b.GetEnumerator();
        int n = 0;
        try { n += e.Current.Key; } catch (InvalidOperationException) { n += 1; }
        if (e.MoveNext()) n += e.Current.Value;
        e.Reset();
        if (e.MoveNext()) n += e.Current.Key;
        e.MoveNext();
        try { n += e.Current.Key; } catch (InvalidOperationException) { n += 2; }
        e.Dispose();
        try { if (e.MoveNext()) n += 4; } catch (ObjectDisposedException) { n += 8; }
        var f = b.GetEnumerator();
        b.Add(4, 1);
        try { if (f.MoveNext()) n += 16; } catch (InvalidOperationException) { n += 32; }
        f.Dispose();
        return n;
    }

    public static int SortedDuplicate(int x)
    {
        var a = ImmutableSortedDictionary.Create<int,int>().Add(1, x);
        int n = 0;
        try { n += a.Add(1, x + 1).Count; } catch (ArgumentException) { n += 1; }
        var b = a.ToBuilder();
        b.Add(1, x);
        try { b.Add(1, x + 1); } catch (ArgumentException) { n += 2; }
        if (b.Remove(KeyValuePair.Create(1, x + 1))) n += 4;
        try { n += b[5]; } catch (KeyNotFoundException) { n += 8; }
        try { n += a[5]; } catch (KeyNotFoundException) { n += 16; }
        return n + b[1] + a[1] + (b.ToImmutable() == a ? 32 : 0);
    }

    public static int SortedNulls(int x)
    {
        var a = ImmutableSortedDictionary.Create<int,int>(null, null).Add(3, x);
        int n = 0;
        try { n += a.RemoveRange(null!).Count; } catch (ArgumentNullException) { n += 1; }
        try { n += a.AddRange(null!).Count; } catch (ArgumentNullException) { n += 2; }
        try { n += a.SetItems(null!).Count; } catch (ArgumentNullException) { n += 4; }
        var b = a.ToBuilder();
        try { b.KeyComparer = null!; } catch (ArgumentNullException) { n += 8; }
        try { b.ValueComparer = null!; } catch (ArgumentNullException) { n += 16; }
        return n + b[3];
    }

    public static int SortedReuse(int x)
    {
        var a = ImmutableSortedDictionary.Create<int,int>().Add(3, x);
        int n = (a.SetItem(3, x) == a ? 1 : 0) + (a.AddRange(a) == a ? 2 : 0);
        n += a.ToImmutableSortedDictionary() == a ? 4 : 0;
        n += a.Clear() == a.Remove(3) ? 8 : 0;
        var b = a.ToBuilder();
        b[3] = x;
        return n + b[3] + (b.ToImmutable() == a ? 16 : 0);
    }

    public static int HashPartial(int x)
    {
        var b = ImmutableDictionary.CreateBuilder<int,int>();
        b[2] = x;
        var a = b.ToImmutable();
        var pairs = new[] { KeyValuePair.Create(1, 7), KeyValuePair.Create(2, x + 1) };
        int n = 0;
        try { b.AddRange(pairs); } catch (ArgumentException) { n += 1; }
        if (b.ContainsKey(1)) n += 2;
        if (b.ToImmutable() == a) n += 4;
        try { n += a.AddRange(pairs).Count; } catch (ArgumentException) { n += 8; }
        var c = a.SetItems(pairs);
        return n + b[2] + a[2] + c[2] + c.Count;
    }

    public static int HashInterface(int x)
    {
        var a = ImmutableDictionary.Create<int,int>().Add(1, x);
        IDictionary<int,int> fixedMap = a;
        int n = fixedMap[1];
        try { fixedMap.Add(9, x); } catch (NotSupportedException) { n += 1; }
        try { fixedMap[1] = 12; } catch (NotSupportedException) { n += 2; }
        try { fixedMap.Remove(1); } catch (NotSupportedException) { n += 4; }
        var b = a.ToBuilder();
        IDictionary<int,int> writable = b;
        writable[1] = x + 1;
        writable.Add(7, 9);
        IReadOnlyDictionary<int,int> view = b.ToImmutable();
        if (writable.Remove(7)) n += 8;
        return n + a[1] + b[1] + view[7] + (b.ContainsKey(7) ? 16 : 0);
    }

    public static int HashInput(int x)
    {
        var pairs = new[] { KeyValuePair.Create(1, x), KeyValuePair.Create(1, x), KeyValuePair.Create(3, 9) };
        var a = ImmutableDictionary.CreateRange(pairs);
        var b = a.RemoveRange(new List<int> { 3, 17 });
        var c = new Dictionary<int,int>(a);
        c[3] = 1;
        var d = ImmutableDictionary.CreateRange(c);
        return a[1] + a[3] + b.Count + d[3] + (a.ContainsValue(9) ? 2 : 0);
    }

    public static int HashReset(int x)
    {
        var b = ImmutableDictionary.CreateBuilder<int,int>();
        b.Add(2, x);
        var e = b.GetEnumerator();
        int n = 0;
        b[2] = x;
        try { if (e.MoveNext()) n += 1; } catch (InvalidOperationException) { n += 2; }
        b[1] = x + 1;
        try { e.Reset(); if (e.MoveNext()) n += e.Current.Key * 4; } catch (InvalidOperationException) { n += 16; }
        e.Dispose();
        var f = b.GetEnumerator();
        b.Remove(42);
        try { if (f.MoveNext()) n += 32; } catch (InvalidOperationException) { n += 64; }
        return n + b[1];
    }

    public static int SortedPartial(int x)
    {
        var b = ImmutableSortedDictionary.CreateBuilder<int,int>();
        b[2] = x;
        var a = b.ToImmutable();
        var pairs = new[] { KeyValuePair.Create(1, 7), KeyValuePair.Create(2, x + 1) };
        int n = 0;
        try { b.AddRange(pairs); } catch (ArgumentException) { n += 1; }
        if (b.ContainsKey(1)) n += 2;
        if (b.ToImmutable() == a) n += 4;
        try { n += a.AddRange(pairs).Count; } catch (ArgumentException) { n += 8; }
        var c = a.SetItems(pairs);
        return n + b[2] + a[2] + c[2] + c.Count;
    }

    public static int SortedInterface(int x)
    {
        var a = ImmutableSortedDictionary.Create<int,int>().Add(1, x);
        IDictionary<int,int> fixedMap = a;
        int n = fixedMap[1];
        try { fixedMap.Add(9, x); } catch (NotSupportedException) { n += 1; }
        try { fixedMap[1] = 12; } catch (NotSupportedException) { n += 2; }
        try { fixedMap.Remove(1); } catch (NotSupportedException) { n += 4; }
        var b = a.ToBuilder();
        IDictionary<int,int> writable = b;
        writable[1] = x + 1;
        writable.Add(7, 9);
        IReadOnlyDictionary<int,int> view = b.ToImmutable();
        if (writable.Remove(7)) n += 8;
        return n + a[1] + b[1] + view[7] + (b.ContainsKey(7) ? 16 : 0);
    }

    public static int SortedInput(int x)
    {
        var pairs = new[] { KeyValuePair.Create(1, x), KeyValuePair.Create(1, x), KeyValuePair.Create(3, 9) };
        var a = ImmutableSortedDictionary.CreateRange(pairs);
        var b = a.RemoveRange(new List<int> { 3, 17 });
        var c = new Dictionary<int,int>(a);
        c[3] = 1;
        var d = ImmutableSortedDictionary.CreateRange(c);
        return a[1] + a[3] + b.Count + d[3] + (a.ContainsValue(9) ? 2 : 0);
    }

    public static int SortedReset(int x)
    {
        var b = ImmutableSortedDictionary.CreateBuilder<int,int>();
        b.Add(2, x);
        var e = b.GetEnumerator();
        int n = 0;
        b[2] = x;
        try { if (e.MoveNext()) n += 1; } catch (InvalidOperationException) { n += 2; }
        b[1] = x + 1;
        try { e.Reset(); if (e.MoveNext()) n += e.Current.Key * 4; } catch (InvalidOperationException) { n += 16; }
        e.Dispose();
        var f = b.GetEnumerator();
        b.Remove(42);
        try { if (f.MoveNext()) n += 32; } catch (InvalidOperationException) { n += 64; }
        return n + b[1];
    }

    public static int ProjectedSources(int x)
    {
        var a = ImmutableDictionary.Create<int,int>().Add(7, 1).Add(-1, 9);
        var b = ImmutableSortedDictionary.Create<int,int>().Add(7, 1).Add(-1, 9);
        var c = a.Values.ToImmutableDictionary(Scale, Bias);
        var d = b.Keys.ToImmutableSortedDictionary(Scale, Bias);
        var e = a.RemoveRange(b.Keys);
        var f = b.RemoveRange(a.Values);
        return x + c[7] + c[63] + d[-7] + d[49] + e.Count + f.Count;
    }

    public static int DuplicateProjection(int x)
    {
        int[] source = { 1, 1, 5 };
        var a = source.ToImmutableDictionary(Scale, Bias);
        var b = source.ToImmutableSortedDictionary(Scale, Bias);
        int n = a[7] + b[35];
        try { n += new[] { 1, 2 }.ToImmutableDictionary(Zero).Count; }
        catch (ArgumentException) { n += 5; }
        return x + n;
    }

    public static int ComparerLocals(int x)
    {
        IComparer<int> order = Comparer<int>.Default;
        IEqualityComparer<int> equal = EqualityComparer<int>.Default;
        var a = ImmutableDictionary.Create<int,int>(equal, equal).Add(2, x);
        var b = ImmutableSortedDictionary.Create<int,int>(order, equal).Add(2, x);
        GC.Collect();
        int n = a[2] + b[2] + order.Compare(x, 0) + equal.GetHashCode(x);
        return n + (a.WithComparers(null, null) == a ? 1 : 0)
            + (b.WithComparers(null, null) == b ? 2 : 0);
    }

    public static int Branches(int x)
    {
        var a = ImmutableDictionary.Create<int,int>().Add(1, x);
        var b = ImmutableSortedDictionary.CreateRange(a).SetItem(1, x + 1);
        var c = a.ToBuilder();
        var d = b.ToBuilder();
        c.AddRange(b.Remove(1).Add(7, 8));
        d.AddRange(a.Remove(1).Add(2, 3));
        var u = c.ToImmutable();
        var v = d.ToImmutable();
        GC.Collect();
        c.Clear();
        d.Clear();
        return a[1] + b[1] + u[7] + v[2] + u.Count + v.Count;
    }
}
