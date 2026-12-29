using System;
using System.Collections.Generic;
using System.Collections.Immutable;

public static class Collections32Cases
{
    private static int Fold(ImmutableList<int> values)
    {
        int result = values.IsEmpty ? 7 : values.Count;
        for (int i = 0; i < values.Count; i++)
            result = unchecked(31 * result + values[i]);
        return result;
    }

    private static int BuilderFold(ImmutableList<int>.Builder values)
    {
        int result = values.Count;
        for (int i = 0; i < values.Count; i++)
            result = unchecked(17 * result + values[i]);
        return result;
    }

    public static int Factory(int x)
    {
        var a = ImmutableList.Create<int>();
        var b = ImmutableList.Create(x);
        var values = new[] { x, -3, 10, x };
        var c = ImmutableList.Create<int>(values);
        var d = ImmutableList.CreateRange(values);
        var e = values.ToImmutableList();
        values[0] = 173;
        GC.Collect();
        return unchecked(Fold(a) + Fold(b) * 13 + Fold(c) * 11 + Fold(d) * 19 + Fold(e) * 23);
    }

    public static int Persistent(int x)
    {
        var first = ImmutableList.Create(x).Add(-3).Insert(0, 17);
        var second = first.AddRange(new[] { x, x, 5 }).InsertRange(1, first);
        var third = second.SetItem(2, 9).Replace(-3, 6).Replace(x, -11, EqualityComparer<int>.Default);
        var fourth = third.Remove(9).Remove(x, null).RemoveAt(1).RemoveRange(0, 2);
        var fifth = fourth.RemoveRange(new[] { 5, 5, x }).RemoveRange(new[] { 6, x }, null);
        GC.Collect();
        return unchecked(Fold(first) + 3 * Fold(second) + 5 * Fold(third) + 7 * Fold(fourth) +
            11 * Fold(fifth) + Fold(fifth.Clear()));
    }

    public static int Sorted(int x)
    {
        var a = ImmutableList.CreateRange(new[] { 7, x, -17, 9, 43 });
        var b = a.Reverse().Reverse(1, 3).GetRange(0, 4);
        var c = b.Sort().Sort(Comparer<int>.Default).Sort(1, 2, null);
        return unchecked(Fold(b) + Fold(c) + c.BinarySearch(x) * 31 +
            c.BinarySearch(8, null) * 37 + c.BinarySearch(1, 3, 9, Comparer<int>.Default));
    }

    public static int Searches(int x)
    {
        var a = ImmutableList.CreateRange(new[] { x, 3, x, -7, x });
        return unchecked((a.Contains(x) ? 3 : 7) + a.IndexOf(x) * 13 +
            a.IndexOf(x, 1, 4, EqualityComparer<int>.Default) * 17 + a.LastIndexOf(x, 3, 4, null) * 31);
    }

    public static int Copies(int x)
    {
        var a = ImmutableList.CreateRange(new[] { x, 17, 7, 3 });
        var dst = new int[8];
        a.CopyTo(dst);
        a.CopyTo(dst, 3);
        a.CopyTo(1, dst, 5, 3);
        return Fold(dst.ToImmutableList());
    }

    public static int Snapshots(int x)
    {
        var a = ImmutableList.CreateBuilder<int>();
        a.Add(x);
        a.AddRange(new[] { 13, x, 9 });
        var first = a.ToImmutable();
        a.Insert(0, 3);
        a.InsertRange(1, first);
        a[0] = 11;
        a.Replace(13, 17);
        a.Replace(x, 21, null);
        var second = a.ToImmutableList();
        var b = second.ToBuilder();
        b.Clear();
        GC.Collect();
        return unchecked(Fold(first) * 31 + Fold(second) + BuilderFold(b) + BuilderFold(a));
    }

    public static int BuilderRemove(int x)
    {
        var b = ImmutableList.CreateRange(new[] { 3, x, 9, x, -3, 6, x, 8, 9, x }).ToBuilder();
        int h = (b.Remove(x) ? 1 : 0) + (b.Remove(7, EqualityComparer<int>.Default) ? 3 : 0);
        b.RemoveAt(1);
        b.RemoveRange(new[] { x, x });
        b.RemoveRange(new[] { -3, -3 }, null);
        b.RemoveRange(0, 2);
        return unchecked(BuilderFold(b) + h);
    }

    public static int BuilderOrder(int x)
    {
        var b = ImmutableList.CreateRange(new[] { x, 2, -4, 9, 3 }).ToBuilder();
        b.Reverse();
        b.Reverse(0, 2);
        var range = b.GetRange(1, 4);
        b.Sort();
        b.Sort(Comparer<int>.Default);
        b.Sort(1, 2, null);
        return unchecked(BuilderFold(b) + Fold(range) * 19 + b.BinarySearch(x) +
            17 * b.BinarySearch(7, null) + 23 * b.BinarySearch(1, 3, 3, Comparer<int>.Default));
    }

    public static int BuilderCopies(int x)
    {
        var a = ImmutableList.CreateRange(new[] { x, 17, 7, 3 }).ToBuilder();
        var dst = new int[8];
        a.CopyTo(dst);
        a.CopyTo(dst, 3);
        a.CopyTo(1, dst, 5, 3);
        return Fold(dst.ToImmutableList());
    }

    public static int BuilderSearches(int x)
    {
        var a = ImmutableList.CreateRange(new[] { x, 7, x, -2, x }).ToBuilder();
        return (a.Contains(x) ? 1 : 0) + 3 * a.IndexOf(x) + 5 * a.IndexOf(x, 1) +
            7 * a.IndexOf(x, 3, 2) + 11 * a.IndexOf(x, 1, 1, null) + 13 * a.LastIndexOf(x) +
            17 * a.LastIndexOf(x, 3) + 19 * a.LastIndexOf(x, 1, 2) +
            23 * a.LastIndexOf(x, 3, 2, EqualityComparer<int>.Default);
    }

    public static int Errors(int x)
    {
        var original = ImmutableList.Create(x);
        var b = original.ToBuilder();
        int h = 0;
        try { _ = original.Insert(2, x); }
        catch (ArgumentOutOfRangeException) { h |= 1; }
        try { _ = original.Replace(9, x); }
        catch (ArgumentException) { h |= 2; }
        try { b.RemoveRange(1, 1); }
        catch (ArgumentOutOfRangeException) { h |= 4; }
        catch (ArgumentException) { h |= 8; }
        try { b.AddRange(null); }
        catch (ArgumentNullException) { h |= 16; }
        try { _ = b[-1]; }
        catch (ArgumentOutOfRangeException) { h |= 32; }
        return unchecked(h + Fold(original) + BuilderFold(b));
    }

    private static int accumulator;
    private static bool Positive(int value) => value > 0;
    private static int Transform(int value) => unchecked(value * 17 - 5);
    private static int Descending(int a, int b) => a == b ? 0 : a < b ? 1 : -1;
    private static void Record(int value) => accumulator = unchecked(31 * accumulator + value);

    public static int ListCallbacks(int x)
    {
        var list = ImmutableList.CreateRange(new[] { x, -3, 9, 15, -5 });
        Predicate<int> predicate = Positive;
        int h = (list.Exists(predicate) ? 1 : 0) + (list.TrueForAll(predicate) ? 2 : 0);
        h = unchecked(h + list.Find(predicate) * 13 + list.FindLast(predicate) * 17);
        h = unchecked(h + Fold(list.FindAll(predicate)) * 31 + Fold(list.RemoveAll(predicate)));
        h = unchecked(h + Fold(list.ConvertAll<int>(Transform)) * 7 + Fold(list.Sort(Descending)) * 11);
        accumulator = 0;
        list.ForEach(Record);
        return unchecked(h + accumulator + Fold(list));
    }

    public static int BuilderCallbacks(int x)
    {
        var b = ImmutableList.CreateRange(new[] { x, -3, 9, 15, -5 }).ToBuilder();
        Predicate<int> predicate = Positive;
        int h = (b.Exists(predicate) ? 1 : 0) + (b.TrueForAll(predicate) ? 2 : 0);
        h = unchecked(h + b.Find(predicate) * 13 + b.FindLast(predicate) * 17);
        h = unchecked(h + Fold(b.FindAll(predicate)) * 31 + Fold(b.ConvertAll<int>(Transform)) * 19);
        var snapshot = b.ToImmutable();
        b.Sort(Descending);
        accumulator = 0;
        b.ForEach(Record);
        int removed = b.RemoveAll(predicate);
        return unchecked(h + accumulator + BuilderFold(b) + removed * 7 + Fold(snapshot));
    }

    public static int PredicateWindows(int x)
    {
        var list = ImmutableList.CreateRange(new[] { x, -3, 9, 15, -5 });
        var b = list.ToBuilder();
        Predicate<int> p = Positive;
        int i = list.FindIndex(p) + 3 * list.FindIndex(1, p) + 7 * list.FindIndex(1, 1, p);
        i += 13 * list.FindLastIndex(p) + 17 * list.FindLastIndex(1, p) + 19 * list.FindLastIndex(3, 2, p);
        int j = b.FindIndex(p) + 3 * b.FindIndex(1, p) + 7 * b.FindIndex(1, 1, p);
        j += 13 * b.FindLastIndex(p) + 17 * b.FindLastIndex(1, p) + 19 * b.FindLastIndex(3, 2, p);
        return i * 31 + j;
    }

    public static int Identity(int x)
    {
        var first = ImmutableList.Create(x);
        var b = first.ToBuilder();
        var saved = b.ToImmutable();
        int h = (first == saved ? 1 : 0) + (first == first.Remove(73) ? 2 : 0);
        if (b.ToImmutable() == saved) h += 4;
        if (first.Clear() == ImmutableList.Create<int>()) h += 8;
        if (first.AddRange(Array.Empty<int>()) == first) h += 16;
        if (first.ToImmutableList() == first) h += 32;
        b.Add(73);
        GC.Collect();
        if (b.ToImmutable() == saved) h += 64;
        return unchecked(h + Fold(saved) + BuilderFold(b));
    }

    public static int SelfSource(int x)
    {
        var b = ImmutableList.CreateRange(new[] { x, 7, -3 }).ToBuilder();
        b.AddRange(b);
        var first = b.ToImmutable();
        b.InsertRange(2, first);
        b.RemoveRange(first);
        return unchecked(Fold(first) * 31 + BuilderFold(b));
    }

    public static int InterfaceSearches(int x)
    {
        var a = ImmutableList.CreateRange(new[] { x, 3, x, 4, x });
        int h = ImmutableList.IndexOf(a, x) + 3 * ImmutableList.IndexOf(a, x, 1) +
            7 * ImmutableList.IndexOf(a, 4, 1, 2) + 11 * ImmutableList.IndexOf(a, 3, EqualityComparer<int>.Default);
        return h + 13 * ImmutableList.LastIndexOf(a, x) + 17 * ImmutableList.LastIndexOf(a, x, 3) +
            19 * ImmutableList.LastIndexOf(a, x, 1, 1) + 23 * ImmutableList.LastIndexOf(a, 4, null);
    }

    public static int SpanSnapshot(int x)
    {
        int[] data = { 9, x, 11, 13 };
        ReadOnlySpan<int> values = data;
        var a = ImmutableList.Create<int>(values.Slice(1, 2));
        data[1] = 19;
        GC.Collect();
        return unchecked(Fold(a) * 13 + Fold(ImmutableList.Create<int>(values.Slice(0, 0))));
    }

    public static int EmptySearches(int x)
    {
        var a = ImmutableList.CreateBuilder<int>();
        int h = a.LastIndexOf(x) + 3 * a.IndexOf(x);
        try { h += 11 * a.LastIndexOf(x, 0, 0); }
        catch (ArgumentOutOfRangeException) { h += 13; }
        try { h += 17 * a.IndexOf(x, 0, 0); }
        catch (ArgumentOutOfRangeException) { h += 19; }
        try { h += 23 * a.BinarySearch(0, 0, x, null); }
        catch (ArgumentOutOfRangeException) { h += 29; }
        return h;
    }

    public static int FailureWindows(int x)
    {
        var a = ImmutableList.CreateRange(new[] { x, 5, 7 });
        int h = 0;
        try { _ = a.Reverse(2, 2); }
        catch (ArgumentOutOfRangeException) { h += 1; }
        catch (ArgumentException) { h += 2; }
        try { _ = a.Sort(1, 3, null); }
        catch (ArgumentOutOfRangeException) { h += 4; }
        catch (ArgumentException) { h += 8; }
        try { _ = a.GetRange(3, 1); }
        catch (ArgumentOutOfRangeException) { h += 16; }
        catch (ArgumentException) { h += 32; }
        try { _ = a.SetItem(3, x); }
        catch (ArgumentOutOfRangeException) { h += 64; }
        catch (ArgumentException) { h += 128; }
        try { a.CopyTo(new int[1]); }
        catch (ArgumentOutOfRangeException) { h += 256; }
        catch (ArgumentException) { h += 512; }
        return unchecked(h + Fold(a));
    }

    public static int SnapshotRecovery(int x)
    {
        var a = ImmutableList.Create(x).ToBuilder();
        var one = a.ToImmutable();
        int h = 0;
        try { a.Replace(57, x); }
        catch (ArgumentException) { h += 1; }
        try { a.InsertRange(0, null); }
        catch (ArgumentNullException) { h += 2; }
        try { _ = a.RemoveAll(null); }
        catch (ArgumentNullException) { h += 4; }
        if (one == a.ToImmutable()) h += 8;
        a.Add(9);
        return unchecked(h + Fold(one) + BuilderFold(a));
    }
}
