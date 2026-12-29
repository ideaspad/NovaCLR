using System;
using System.Collections.Generic;
using System.Collections.Immutable;

public static class ImmutableArray32Cases
{
    private static int Fold(ImmutableArray<int> a)
    {
        int h = a.IsEmpty ? 19 : a.Length;
        for (int i = 0; i < a.Length; ++i)
            h = unchecked(h * 31 + a[i]);
        return h;
    }

    public static int DefaultValue(int x)
    {
        ImmutableArray<int> a = default;
        var empty = ImmutableArray.Create<int>();
        int h = (a.IsDefault ? 1 : 0) + (a.IsDefaultOrEmpty ? 2 : 0);
        if (empty.IsDefault) h += 4;
        if (empty.IsDefaultOrEmpty) h += 8;
        if (empty == a) h += 16;
        if (empty != a) h += 32;
        if (empty.Equals(ImmutableArray.Create<int>())) h += 64;
        try { h += a.Length; }
        catch (NullReferenceException) { h += 128; }
        return unchecked(x + h + Fold(empty));
    }

    public static int FixedFactories(int x)
    {
        var a = ImmutableArray.Create(x);
        var b = ImmutableArray.Create(x, 3);
        var c = ImmutableArray.Create(7, x, 4);
        var d = ImmutableArray.Create(9, x, -5, 8);
        int h = 0;
        foreach (int item in d) h = unchecked(h * 17 + item);
        return unchecked(Fold(a) + Fold(b) * 7 + Fold(c) * 11 + Fold(d) * 13 + h);
    }

    public static int RangeFactories(int x)
    {
        var input = new[] { 3, x, 9, 11, x };
        var a = ImmutableArray.Create<int>(input);
        var b = ImmutableArray.Create(input, 1, 3);
        var c = ImmutableArray.Create(a, 2, 2);
        var d = ImmutableArray.CreateRange(input);
        var e = ImmutableArray.ToImmutableArray<int>((IEnumerable<int>)input);
        input[1] = 93;
        GC.Collect();
        return unchecked(Fold(a) + 3 * Fold(b) + 5 * Fold(c) + 7 * Fold(d) + 11 * Fold(e));
    }

    public static int SpanFactories(int x)
    {
        int[] input = { 5, 8, x, -3 };
        Span<int> span = input.AsSpan(1, 3);
        ReadOnlySpan<int> view = span;
        var a = ImmutableArray.Create<int>(view);
        var b = ImmutableArray.Create<int>(span);
        var c = view.ToImmutableArray();
        var d = span.ToImmutableArray();
        input[2] = 917;
        GC.Collect();
        return unchecked(Fold(a) + 3 * Fold(b) + 5 * Fold(c) + 7 * Fold(d));
    }

    public static int Binary(int x)
    {
        var a = ImmutableArray.Create(9, x, -7, 5).Sort();
        var b = a.Sort(Comparer<int>.Default).Sort(1, 2, null);
        return unchecked(Fold(a) + 3 * Fold(b) + b.BinarySearch(x) * 7 +
            b.BinarySearch(-10, null) * 13 + b.BinarySearch(1, 2, 9) * 17 +
            b.BinarySearch(1, 3, 10, Comparer<int>.Default) * 23);
    }

    public static int Append(int x)
    {
        var a = ImmutableArray.Create(x, 3);
        int[] v = { x, -5 };
        ReadOnlySpan<int> span = v;
        var b = a.Add(x).AddRange(v).AddRange(v, 1).AddRange(a).AddRange(a, 1);
        var c = b.AddRange((IEnumerable<int>)v).AddRange(span);
        return unchecked(Fold(a) + 3 * Fold(b) + 7 * Fold(c));
    }

    public static int Insertions(int x)
    {
        int[] v = { 7, x };
        ReadOnlySpan<int> span = v;
        var a = ImmutableArray.Create(x, 5);
        var b = a.Insert(1, x).InsertRange(1, v).InsertRange(0, a);
        var c = b.InsertRange(3, (IEnumerable<int>)v).InsertRange(1, span);
        return unchecked(Fold(a) + 3 * Fold(b) + 7 * Fold(c));
    }

    public static int Persistence(int x)
    {
        var a = ImmutableArray.Create(x, 7, x, 5);
        var b = a.SetItem(2, 13).Replace(13, 23).Replace(x, 27, null);
        var c = b.Remove(23).Remove(8, EqualityComparer<int>.Default).RemoveAt(1);
        var d = b.RemoveRange(1, 2).Slice(0, 1);
        GC.Collect();
        return unchecked(Fold(a) * 3 + Fold(b) * 5 + Fold(c) * 7 + Fold(d) + Fold(c.Clear()));
    }

    public static int RemoveOccurrences(int x)
    {
        int[] v = { x, x };
        ReadOnlySpan<int> span = v;
        var a = ImmutableArray.Create(x, 7, x, x).Add(x);
        var b = ImmutableArray.Create(x, 7);
        int h = unchecked(Fold(a.RemoveRange(v, null)) + 3 * Fold(a.RemoveRange(span, null)));
        h = unchecked(h + Fold(a.RemoveRange(b)) * 5 + Fold(a.RemoveRange(b, null)) * 7);
        return unchecked(h + Fold(a.RemoveRange((IEnumerable<int>)v)) * 11 +
            Fold(a.RemoveRange((IEnumerable<int>)v, EqualityComparer<int>.Default)) * 13);
    }

    public static int Searches(int x)
    {
        var a = ImmutableArray.Create(x, 3, x, 5);
        int h = (a.Contains(x) ? 1 : 0) + (a.Contains(8, null) ? 2 : 0);
        h += 3 * a.IndexOf(x) + 5 * a.IndexOf(x, 1) + 7 * a.IndexOf(x, 2, 1);
        h += 11 * a.IndexOf(x, 3, null) + 13 * a.IndexOf(x, 1, 3, EqualityComparer<int>.Default);
        return h + 17 * a.LastIndexOf(x) + 19 * a.LastIndexOf(x, 1) +
            23 * a.LastIndexOf(x, 3, 2) + 29 * a.LastIndexOf(x, 2, 2, null);
    }

    public static int Copy(int x)
    {
        var a = ImmutableArray.Create(x, 17, 6);
        var dst = new int[10];
        a.CopyTo(dst);
        a.CopyTo(dst, 3);
        a.CopyTo(0, dst, 5, 2);
        a.CopyTo(dst.AsSpan(7));
        return Fold(ImmutableArray.CreateRange(dst));
    }

    public static int BuilderCapacity(int x)
    {
        var b = ImmutableArray.CreateBuilder<int>();
        int h = b.Capacity;
        b.Add(x);
        b.Capacity = 3;
        b.Count = 3;
        b[1] = 73;
        h = unchecked(h * 13 + b[0] + b[1] * 17 + b[2] + b.Count);
        var a = b.MoveToImmutable();
        h = unchecked(h * 11 + b.Count + b.Capacity + Fold(a));
        b.Add(7);
        b.Add(x);
        var c = b.DrainToImmutable();
        return unchecked(h + b.Count + b.Capacity * 7 + Fold(c));
    }

    public static int BuilderSnapshot(int x)
    {
        var a = ImmutableArray.Create(7, x, 9);
        var b = a.ToBuilder();
        var first = b.ToImmutable();
        b.Insert(1, x);
        b.InsertRange(2, a);
        b.InsertRange(0, new[] { 7, x });
        var second = b.ToImmutableArray();
        b.Clear();
        GC.Collect();
        return unchecked(Fold(first) + Fold(second) * 13 + Fold(a) * 31 + b.Count);
    }

    public static int BuilderAppend(int x)
    {
        var b = ImmutableArray.CreateBuilder<int>(3);
        int[] v = { x, 19 };
        var a = ImmutableArray.Create(x, -1);
        ReadOnlySpan<int> span = v;
        b.AddRange(v);
        b.AddRange(v, 1);
        b.AddRange(a);
        b.AddRange(a, 1);
        b.AddRange(a.ToBuilder());
        b.AddRange((IEnumerable<int>)v);
        b.AddRange(span);
        return unchecked(Fold(b.ToImmutable()) + b.Capacity * 13 + b.Count);
    }

    public static int BuilderEdit(int x)
    {
        var b = ImmutableArray.Create(x, 3, x, -27).ToBuilder();
        b.AddRange(new[] { 11, x, 19, 23, 17, x });
        int h = b.Contains(x) ? 1 : 0;
        b.Replace(3, x);
        b.Replace(11, 27, EqualityComparer<int>.Default);
        if (b.Remove(19)) h += 2;
        if (b.Remove(x, null)) h += 4;
        b.RemoveAt(2);
        b.RemoveRange(1, 1);
        b.RemoveRange(new[] { x });
        b.RemoveRange(new[] { x, 47 }, null);
        b.Reverse();
        h = unchecked(h + Fold(b.ToImmutable()));
        b.Sort();
        b.Sort(Comparer<int>.Default);
        b.Sort(0, 2, null);
        return unchecked(h + Fold(ImmutableArray.CreateRange(b.ToArray())));
    }

    public static int BuilderSearches(int x)
    {
        var a = ImmutableArray.Create(x, 3, x, 5).ToBuilder();
        int h = 3 * a.IndexOf(x) + 5 * a.IndexOf(x, 1) + 7 * a.IndexOf(x, 2, 1);
        h += 11 * a.IndexOf(x, 3, null) + 13 * a.IndexOf(x, 1, 3, EqualityComparer<int>.Default);
        return h + 17 * a.LastIndexOf(x) + 19 * a.LastIndexOf(x, 1) +
            23 * a.LastIndexOf(x, 3, 2) + 29 * a.LastIndexOf(x, 2, 2, null);
    }

    public static int BuilderCopy(int x)
    {
        var a = ImmutableArray.Create(x, 17, 6).ToBuilder();
        var dst = new int[10];
        a.CopyTo(dst);
        a.CopyTo(dst, 3);
        a.CopyTo(0, dst, 5, 2);
        a.CopyTo(dst.AsSpan(7));
        return Fold(ImmutableArray.CreateRange(dst));
    }

    private static bool Positive(int value) => value > 0;
    private static int Descending(int a, int b) => a == b ? 0 : a < b ? 1 : -1;

    public static int Callback(int x)
    {
        var a = ImmutableArray.Create(x, -17, 5, 3);
        var b = a.ToBuilder();
        b.Sort(Descending);
        var previous = b.ToImmutable();
        b.RemoveAll(Positive);
        return unchecked(Fold(a.Sort(Descending)) + 3 * Fold(a.RemoveAll(Positive)) +
            5 * Fold(previous) + 7 * Fold(b.ToImmutable()));
    }

    private static int Map(int x) => unchecked(13 * x - 7);
    private static int Combine(int x, int argument) => unchecked(11 * x + argument);

    public static int Projections(int x)
    {
        var a = ImmutableArray.Create(x, -7, 5, 3);
        var b = ImmutableArray.CreateRange<int, int>(a, Map);
        var c = ImmutableArray.CreateRange<int, int>(a, 1, 2, Map);
        var d = ImmutableArray.CreateRange<int, int, int>(a, Combine, x);
        var e = ImmutableArray.CreateRange<int, int, int>(a, 0, 3, Combine, x);
        return unchecked(Fold(b) + Fold(c) * 3 + Fold(d) * 5 + Fold(e) * 7);
    }

    public static int GenericAppend(int x)
    {
        int[] data = { 13, x, 54 };
        ReadOnlySpan<int> span = data;
        var a = ImmutableArray.Create(3, x);
        var b = a.AddRange<int>(a).AddRange<int>(data);
        var c = a.ToBuilder();
        c.AddRange<int>(data);
        c.AddRange<int>(span);
        c.AddRange<int>(a);
        c.AddRange<int>(a.ToBuilder());
        return unchecked(Fold(b) + 31 * Fold(c.ToImmutable()));
    }

    public static int FailureAndRecovery(int x)
    {
        var a = ImmutableArray.Create(13, x, 7);
        var b = a.ToBuilder();
        int h = 0;
        try { _ = a[3]; }
        catch (IndexOutOfRangeException) { h += 1; }
        try { _ = a.SetItem(3, x); }
        catch (ArgumentOutOfRangeException) { h += 2; }
        try { _ = a.Insert(-1, 9); }
        catch (ArgumentOutOfRangeException) { h += 4; }
        try { _ = a.Replace(53, x); }
        catch (ArgumentException) { h += 8; }
        try { b.Capacity = 2; }
        catch (ArgumentException) { h += 16; }
        try { b.Count = -1; }
        catch (ArgumentOutOfRangeException) { h += 32; }
        b.Capacity = 7;
        try { _ = b.MoveToImmutable(); }
        catch (InvalidOperationException) { h += 64; }
        GC.Collect();
        return unchecked(h + Fold(a) + 3 * Fold(b.DrainToImmutable()) + 7 * b.Capacity);
    }

    public static int CopyIsolation(int x)
    {
        var a = ImmutableArray.Create(x, 7, 1);
        var b = a.ToBuilder();
        var c = b.ToImmutable();
        var d = b.ToImmutable();
        int h = (a == c ? 1 : 0) + (c == d ? 2 : 0);
        if (a == a.Remove(83)) h += 4;
        if (a == a.AddRange(Array.Empty<int>())) h += 8;
        if (a == a.Slice(0, a.Length)) h += 16;
        if (a == a.RemoveRange(0, 0)) h += 32;
        b.AddRange(b);
        b[0] = 79;
        return unchecked(h + Fold(c) + 5 * Fold(b.ToImmutable()));
    }

    public static int BuilderResize(int x)
    {
        var b = ImmutableArray.CreateBuilder<int>(0);
        int h = b.Capacity;
        b.Add(x);
        h = unchecked(h * 31 + b.Capacity);
        b.Count = 5;
        b[2] = 7;
        h = unchecked(h * 31 + b.Capacity);
        b.Count = 1;
        b.Count = 3;
        h = unchecked(h * 31 + b[2]);
        b.Replace(83, 9);
        var a = b.DrainToImmutable();
        return unchecked(h + Fold(a) + b.Count + b.Capacity);
    }

    public static int DuplicateRemovals(int x)
    {
        var a = ImmutableArray.Create(x, 13, x, 7).Add(x);
        var b = a.ToBuilder();
        var duplicates = new[] { x, x };
        b.RemoveRange(duplicates);
        return unchecked(Fold(b.ToImmutable()) + 3 * Fold(a.RemoveRange(duplicates, null)));
    }

    public static int InvalidBuilderIndex(int x)
    {
        var b = ImmutableArray.CreateBuilder<int>(5);
        b.Add(x);
        int h = 0;
        try { _ = b[1]; }
        catch (IndexOutOfRangeException) { h += 1; }
        catch (ArgumentOutOfRangeException) { h += 2; }
        try { b[-1] = x; }
        catch (IndexOutOfRangeException) { h += 4; }
        catch (ArgumentOutOfRangeException) { h += 8; }
        try { b.Count = -1; }
        catch (ArgumentOutOfRangeException) { h += 16; }
        try { b.Capacity = 0; }
        catch (ArgumentOutOfRangeException) { h += 32; }
        catch (ArgumentException) { h += 64; }
        try { b.RemoveRange(0, 2); }
        catch (ArgumentOutOfRangeException) { h += 128; }
        catch (ArgumentException) { h += 256; }
        return unchecked(h + b.Count + b[0]);
    }

    public static int EnumeratorBoundaries(int x)
    {
        var a = ImmutableArray.Create(x, -4);
        var e = a.GetEnumerator();
        int h = 0;
        try { h = e.Current; }
        catch (IndexOutOfRangeException) { h += 1; }
        if (e.MoveNext()) h = unchecked(h * 3 + e.Current);
        var copy = e;
        GC.Collect();
        if (e.MoveNext()) h = unchecked(h * 5 + e.Current);
        h = unchecked(h * 17 + copy.Current);
        if (e.MoveNext()) h += 19;
        try { h = e.Current; }
        catch (IndexOutOfRangeException) { h += 29; }
        if (copy.MoveNext()) h = unchecked(h + copy.Current);
        return h;
    }

    public static int DefaultErrors(int x)
    {
        ImmutableArray<int> a = default;
        int h = 0;
        try { _ = a.Add(x); }
        catch (NullReferenceException) { h += 1; }
        catch (InvalidOperationException) { h += 2; }
        try { _ = a.Clear(); }
        catch (NullReferenceException) { h += 4; }
        catch (InvalidOperationException) { h += 8; }
        try { _ = a.GetEnumerator(); }
        catch (NullReferenceException) { h += 16; }
        catch (InvalidOperationException) { h += 32; }
        try { _ = a.ToBuilder(); }
        catch (NullReferenceException) { h += 64; }
        catch (InvalidOperationException) { h += 128; }
        return unchecked(h + x);
    }

    public static int CopyFailures(int x)
    {
        var a = ImmutableArray.Create(x, 8);
        var b = a.ToBuilder();
        var dst = new[] { 17 };
        int h = 0;
        try { a.CopyTo(dst); }
        catch (ArgumentOutOfRangeException) { h += 1; }
        catch (ArgumentException) { h += 2; }
        try { b.CopyTo(dst); }
        catch (ArgumentOutOfRangeException) { h += 4; }
        catch (ArgumentException) { h += 8; }
        try { a.CopyTo(dst.AsSpan()); }
        catch (ArgumentOutOfRangeException) { h += 16; }
        catch (ArgumentException) { h += 32; }
        try { b.CopyTo(dst.AsSpan()); }
        catch (ArgumentOutOfRangeException) { h += 64; }
        catch (ArgumentException) { h += 128; }
        return unchecked(h + dst[0] + x);
    }

    public static int EmptyResult(int x)
    {
        var empty = ImmutableArray.Create<int>();
        var b = empty.ToBuilder();
        int h = b.Capacity;
        var a = ImmutableArray.Create(x);
        if (a.Clear() == empty) h += 32;
        if (a.RemoveAt(0) == empty) h += 64;
        if (empty == a.Remove(x)) h += 128;
        if (a.RemoveAll(Positive) == a) h += 256;
        if (a.Sort() == a) h += 512;
        if (a.Equals(ImmutableArray.Create(x))) h += 1024;
        return h;
    }

    public static int CaptureLimits(int x)
    {
        var a = ImmutableArray.Create(x, 3);
        var b = a.ToBuilder();
        int h = 0;
        try { _ = a.IndexOf(1, int.MinValue); }
        catch (ArgumentOutOfRangeException) { h += 1; }
        try { _ = b.LastIndexOf(x, int.MaxValue); }
        catch (ArgumentOutOfRangeException) { h += 2; }
        try { _ = a.Slice(int.MaxValue, 17); }
        catch (ArgumentOutOfRangeException) { h += 4; }
        try { _ = a.BinarySearch(1, int.MaxValue, 3); }
        catch (ArgumentOutOfRangeException) { h += 8; }
        catch (ArgumentException) { h += 16; }
        try { b.RemoveAt(int.MaxValue); }
        catch (ArgumentOutOfRangeException) { h += 32; }
        return unchecked(h + b.Count + x);
    }

    public static int EmptyIdentities(int x)
    {
        var empty = ImmutableArray.Create<int>();
        var one = ImmutableArray.Create(x);
        int h = 0;
        if (empty == one.RemoveRange(0, 1)) h += 1;
        if (empty == one.RemoveRange(one)) h += 2;
        if (empty == one.RemoveAll(Positive)) h += 4;
        if (empty == one.Slice(1, 0)) h += 8;
        if (empty == ImmutableArray.Create<int>(Array.Empty<int>())) h += 16;
        if (empty == ImmutableArray.CreateRange(Array.Empty<int>())) h += 32;
        if (empty == ImmutableArray.CreateBuilder<int>().ToImmutable()) h += 64;
        if (empty == ImmutableArray.CreateBuilder<int>(0).MoveToImmutable()) h += 128;
        if (empty == ImmutableArray.CreateBuilder<int>().DrainToImmutable()) h += 256;
        return h;
    }
}
