using System;
using System.Collections;
using System.Collections.Generic;
using System.Linq;
using Builder = System.Runtime.CompilerServices.ReadOnlyCollectionBuilder<int>;

public static class EnumerableBuilders32Cases
{
    public static int Mutation(int x)
    {
        var b = new Builder();
        int flags = b.Count == 0 && b.Capacity == 0 ? 1 : 0;
        b.Add(8);
        b.Insert(0, x);
        b.Insert(2, 8);
        if (b[0] == x && b.Count == 3 && b.Capacity == 4) flags |= 2;
        b[0] = 3;
        if (b.Contains(8) && b.IndexOf(8) == 1 && b.IndexOf(9) == -1) flags |= 4;
        if (b.Remove(8) && !b.Remove(19)) flags |= 8;
        b.RemoveAt(0);
        if (b.Count == 1 && b[0] == 8) flags |= 16;
        b.Clear();
        if (b.Capacity == 4 && b.Count == 0) flags |= 32;
        return x ^ flags;
    }

    public static int Capacity(int x)
    {
        var b = new Builder(3);
        int flags = b.Capacity == 3 ? 1 : 0;
        b.Add(x);
        b.Add(2);
        b.Capacity = 2;
        if (b.Capacity == 2 && b[0] == x) flags |= 2;
        b.Add(4);
        if (b.Capacity == 4) flags |= 4;
        try { b.Capacity = 2; }
        catch (ArgumentOutOfRangeException) { flags |= 8; }
        b.Clear();
        b.Capacity = 0;
        if (b.Capacity == 0) flags |= 16;
        return x ^ flags;
    }

    public static int ArraySource(int x)
    {
        int[] source = { x, 2, 3, 4, 5 };
        var b = new Builder(source);
        source[0] = ~x;
        int flags = b[0] == x && b.Capacity == 5 ? 1 : 0;
        b.Reverse(1, 3);
        if (b[1] == 4 && b[3] == 2) flags |= 2;
        b.Reverse();
        int[] target = new int[7];
        b.CopyTo(target, 1);
        if (target[0] == 0 && target[1] == 5 && target[5] == x && target[6] == 0) flags |= 4;
        var snapshot = b.ToArray();
        b[0] = 6;
        if (snapshot[0] == 5 && snapshot.Length == 5) flags |= 8;
        return x ^ flags;
    }

    public static int Transfer(int x)
    {
        var b = new Builder(10);
        b.Add(x);
        b.Add(7);
        var first = b.ToReadOnlyCollection();
        int flags = b.Capacity == 0 && b.Count == 0 ? 1 : 0;
        GC.Collect();
        b.Add(9);
        var second = b.ToReadOnlyCollection();
        if (first.Count == 2 && first[0] == x && first.IndexOf(7) == 1) flags |= 2;
        if (second.Count == 1 && second.Contains(9)) flags |= 4;
        var copy = new Builder(first);
        copy[1] = 4;
        if (copy.Count == 2 && first[1] == 7) flags |= 8;
        return x ^ flags;
    }

    public static int FullTransfer(int x)
    {
        var b = new Builder(new int[] { x, 3 });
        var before = b.ToReadOnlyCollection();
        b.Add(8);
        if (before[0] == x && before[1] == 3) x ^= 1;
        if (b.Count == 1 && b[0] == 8) x ^= 2;
        return x;
    }

    public static int Empty(int x)
    {
        var b = new Builder(7);
        var a = b.ToArray();
        var c = b.ToArray();
        var first = b.ToReadOnlyCollection();
        var second = b.ToReadOnlyCollection();
        int flags = a == c ? 1 : 0;
        if (first == second) flags |= 2;
        if (b.Count == 0 && b.Capacity == 0) flags |= 4;
        if (a.Length == 0 && first.Count == 0 && second.Count == 0) flags |= 8;
        return x ^ flags;
    }

    public static int Enumerator(int x)
    {
        var b = new Builder(new int[] { x, 3, 4 });
        var e = b.GetEnumerator();
        var alias = e;
        int result = e.Current == 0 ? 1 : 0;
        if (e.MoveNext() && alias.Current == x) result |= 2;
        if (alias.MoveNext() && e.Current == 3) result |= 4;
        ((IEnumerator)e).Reset();
        if (e.MoveNext() && e.Current == x) result |= 8;
        while (e.MoveNext()) { }
        if (e.Current == 0 && !e.MoveNext()) result |= 16;
        e.Dispose();
        return x ^ result;
    }

    public static int Invalidation(int x)
    {
        var b = new Builder(new int[] { x, 1 });
        var e = b.GetEnumerator();
        b.Capacity = 7;
        int flags = e.MoveNext() ? 1 : 0;
        b[0] = x;
        try { e.MoveNext(); }
        catch (InvalidOperationException) { flags |= 2; }
        e = b.GetEnumerator();
        b.ToReadOnlyCollection();
        try { e.MoveNext(); }
        catch (InvalidOperationException) { flags |= 4; }
        e = b.GetEnumerator();
        b.Clear();
        try { e.MoveNext(); }
        catch (InvalidOperationException) { flags |= 8; }
        return x ^ flags;
    }

    public static int Bounds(int x)
    {
        int flags = 0;
        try { _ = new Builder(-1); }
        catch (ArgumentOutOfRangeException) { flags |= 1; }
        try { _ = new Builder((IEnumerable<int>)null); }
        catch (ArgumentNullException) { flags |= 2; }
        var b = new Builder(6);
        b.Add(x);
        try { _ = b[1]; }
        catch (ArgumentOutOfRangeException) { flags |= 4; }
        try { b[-1] = 7; }
        catch (ArgumentOutOfRangeException) { flags |= 8; }
        catch (IndexOutOfRangeException) { flags |= 16; }
        try { b.Insert(2, 9); }
        catch (ArgumentOutOfRangeException) { flags |= 32; }
        try { b.RemoveAt(1); }
        catch (ArgumentOutOfRangeException) { flags |= 64; }
        return x ^ flags;
    }

    public static int CopyErrors(int x)
    {
        var b = new Builder(new int[] { x, ~x });
        int flags = 0;
        try { b.CopyTo(null, 0); }
        catch (ArgumentNullException) { flags |= 1; }
        try { b.CopyTo(new int[2], -1); }
        catch (ArgumentOutOfRangeException) { flags |= 2; }
        try { b.CopyTo(new int[2], 1); }
        catch (ArgumentException) { flags |= 4; }
        try { b.Reverse(0, -1); }
        catch (ArgumentOutOfRangeException) { flags |= 8; }
        try { b.Reverse(2, 1); }
        catch (ArgumentOutOfRangeException) { flags |= 16; }
        catch (ArgumentException) { flags |= 32; }
        if (b.Count == 2 && b[0] == x) flags |= 64;
        return x ^ flags;
    }

    public static int EnumerableSource(int x)
    {
        var values = new List<int> { x, 5 };
        var b = new Builder(values);
        if (b[0] == x && b.Count == 2) x ^= 1;
        var source = Enumerable.Range(3, 5).Where(n => n % 2 != 0);
        var projected = new Builder(source);
        if (projected[0] == 3 && projected[2] == 7 && projected.Count == 3) x ^= 2;
        return x;
    }

    public static int NegativeIndices(int x)
    {
        var b = new Builder(5);
        b.Add(x);
        int flags = 0;
        try { _ = b[-1]; }
        catch (ArgumentOutOfRangeException) { flags |= 1; }
        catch (IndexOutOfRangeException) { flags |= 2; }
        try { b.Insert(-1, x); }
        catch (ArgumentOutOfRangeException) { flags |= 4; }
        catch (IndexOutOfRangeException) { flags |= 8; }
        try { b.RemoveAt(-1); }
        catch (ArgumentOutOfRangeException) { flags |= 16; }
        catch (IndexOutOfRangeException) { flags |= 32; }
        try { b.Reverse(-1, 0); }
        catch (ArgumentOutOfRangeException) { flags |= 64; }
        catch (ArgumentException) { flags |= 128; }
        return x ^ flags;
    }

    public static int SpareSpace(int x)
    {
        var b = new Builder(5);
        b.Add(9);
        int flags = 0;
        try { b.Reverse(0, 4); }
        catch (ArgumentOutOfRangeException) { flags |= 1; }
        catch (ArgumentException) { flags |= 2; }
        if (b[0] == 9) flags |= 4;
        try { b[2] = x; }
        catch (ArgumentOutOfRangeException) { flags |= 8; }
        catch (IndexOutOfRangeException) { flags |= 16; }
        try { _ = b[2]; }
        catch (ArgumentOutOfRangeException) { flags |= 32; }
        catch (IndexOutOfRangeException) { flags |= 64; }
        return x ^ flags;
    }

    public static int EmptyVersions(int x)
    {
        var b = new Builder(5);
        var e = b.GetEnumerator();
        b.ToReadOnlyCollection();
        int flags = b.Capacity == 5 ? 1 : 0;
        try { e.MoveNext(); }
        catch (InvalidOperationException) { flags |= 2; }
        e = b.GetEnumerator();
        b.Reverse();
        try { e.MoveNext(); }
        catch (InvalidOperationException) { flags |= 4; }
        b.Add(x);
        e = b.GetEnumerator();
        b.Remove(~x);
        if (e.MoveNext()) flags |= 8;
        e.Dispose();
        if (e.Current == x) flags |= 16;
        return x ^ flags;
    }

    public static int AliasAndQuery(int x)
    {
        var original = new Builder();
        original.Add(7);
        original.Add(5);
        Builder alias = original;
        var copy = new Builder(original);
        var array = original.ToReadOnlyCollection();
        if (alias.Count == 0 && array.Count == 2) x ^= 1;
        alias.Add(6);
        if (copy[0] == 7 && original[0] == 6) x ^= 2;
        if (copy.Sum() == 12) x ^= 4;
        var plain = new List<int>(copy);
        if (plain[0] == 7 && plain[1] == 5) x ^= 8;
        return x;
    }

    public static int ForEach(int x)
    {
        var b = new Builder(new int[] { 2, 3, 5, 7 });
        int sum = 0;
        foreach (int value in b) sum = 3 * sum + value;
        return x ^ sum;
    }

    public static int CapacityRange(int x)
    {
        var b = new Builder(8);
        b.Add(9);
        b.Add(7);
        b.Reverse(0, 7);
        int bits = b[0] == 0 && b[1] == 0 ? 1 : 0;
        b.Reverse(0, 7);
        if (b[0] == 9 && b[1] == 7) bits |= 2;
        b.Reverse(0, 7);
        b.Capacity = 8;
        b.Reverse(0, 7);
        if (b[0] == 9) bits |= 4;
        b.Reverse(0, 7);
        b.Capacity = 9;
        b.Reverse(0, 7);
        if (b[0] == 0) bits |= 8;
        return x ^ bits;
    }

    public static int Removed(int x)
    {
        var b = new Builder(8);
        b.Add(5);
        b.Add(9);
        b.RemoveAt(1);
        b.Reverse(0, 2);
        int bits = b[0] == 9 ? 1 : 0;
        b.Add(7);
        b.Add(8);
        b.Clear();
        b.Add(3);
        b.Reverse(0, 3);
        if (b[0] == 8) bits |= 2;
        b.Add(6);
        b.Add(11);
        b.Remove(6);
        b.Reverse(0, 3);
        if (b[0] == 11) bits |= 4;
        return x ^ bits;
    }

    public static int Inserted(int x)
    {
        var b = new Builder(9);
        b.Add(5);
        b.Reverse(0, 5);
        b.Add(6);
        b.Insert(0, 7);
        b.Reverse(0, 5);
        int flags = b[0] == 5 ? 1 : 0;
        b.Reverse(0, 5);
        b.Add(8);
        b.Add(9);
        b.Reverse(0, 5);
        if (b[0] == 9) flags |= 2;
        return x ^ flags;
    }
}
