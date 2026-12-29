#nullable disable
using System;
using System.Collections.Immutable;
using System.Collections.Generic;

public static class ImmutableExtra32Cases
{
    public static int StackVersions(int x)
    {
        var empty = ImmutableStack<int>.Empty;
        var a = empty.Push(x);
        var b = a.Push(x + 3);
        var c = b.Pop(out int head);
        return (a == c ? 1 : 0) + (b.Clear() == empty ? 2 : 0) + (empty.IsEmpty ? 4 : 0)
            + (empty == ImmutableStack.Create<int>() ? 8 : 0) + a.Peek() + b.Peek() * 31 + head + (c.Pop().IsEmpty ? 99 : -99);
    }

    public static int QueueVersions(int x)
    {
        var empty = ImmutableQueue<int>.Empty;
        var a = empty.Enqueue(x);
        var b = a.Enqueue(x + 3);
        var c = b.Dequeue(out int head);
        return (a == c ? 1 : 0) + (b.Clear() == empty ? 2 : 0) + (empty.IsEmpty ? 4 : 0)
            + (empty == ImmutableQueue.Create<int>() ? 8 : 0) + b.Peek() + c.Peek() * 31 + head + (c.Dequeue() == empty ? 99 : -99);
    }

    public static int StackFactories(int x)
    {
        int[] input = { x, x + 1, 3 };
        var a = ImmutableStack.Create(x);
        var b = ImmutableStack.Create<int>(input);
        var c = ImmutableStack.CreateRange(input);
        var d = ImmutableStack.Create<int>(new ReadOnlySpan<int>(input));
        input[1] = 9;
        int hash = a.Peek() + b.Pop().Peek() + d.Pop().Peek();
        foreach (var value in c) hash = hash * 31 + value;
        return hash;
    }

    public static int QueueFactories(int x)
    {
        int[] input = { x, x + 1, 3 };
        var a = ImmutableQueue.Create(x);
        var b = ImmutableQueue.Create<int>(input);
        var c = ImmutableQueue.CreateRange(input);
        var d = ImmutableQueue.Create<int>(new ReadOnlySpan<int>(input));
        input[1] = 9;
        int hash = a.Peek() + b.Dequeue().Peek() + d.Dequeue().Peek();
        foreach (var value in c) hash = hash * 31 + value;
        return hash;
    }

    public static int EmptyStack(int x)
    {
        var empty = ImmutableStack.Create<int>();
        try { return empty.Peek(); }
        catch (InvalidOperationException) { x += 43; }
        try { return empty.Pop(out x).Peek(); }
        catch (InvalidOperationException) { return x + 30; }
    }

    public static int EmptyQueue(int x)
    {
        var empty = ImmutableQueue.Create<int>();
        try { return empty.Peek(); }
        catch (InvalidOperationException) { x += 43; }
        try { return empty.Dequeue(out x).Peek(); }
        catch (InvalidOperationException) { return x + 30; }
    }

    public static int StackInterface(int x)
    {
        IImmutableStack<int> s = ImmutableStack.Create(x);
        var t = s.Push(7);
        var u = t.Pop(out int value);
        return (s == u ? 1 : 0) + (u.Clear().IsEmpty ? 2 : 0) + value + t.Pop().Peek();
    }

    public static int QueueInterface(int x)
    {
        IImmutableQueue<int> s = ImmutableQueue.Create(x);
        var t = s.Enqueue(7);
        var u = t.Dequeue(out int value);
        return (s == u ? 1 : 0) + (u.Clear().IsEmpty ? 2 : 0) + value + t.Dequeue().Peek();
    }

    public static int EnumeratorState(int x)
    {
        var stack = ImmutableStack.Create(x).Push(99);
        var a = stack.GetEnumerator();
        int result = 0;
        try { result = a.Current; }
        catch (InvalidOperationException) { result = 11; }
        if (a.MoveNext()) result += a.Current;
        var copy = a;
        while (a.MoveNext()) result = result * 31 + a.Current;
        try { result += a.Current; }
        catch (InvalidOperationException) { result += 33; }
        return result + copy.Current;
    }

    public static int NullArguments(int x)
    {
        try { return ImmutableQueue.CreateRange<int>(null).Peek(); }
        catch (ArgumentNullException) { x += 13; }
        try { return ImmutableStack.Create<int>((int[])null).Peek(); }
        catch (ArgumentNullException) { return x + 7; }
    }

    public static int SortedSetVersions(int x)
    {
        var empty = ImmutableSortedSet.Create<int>();
        var a = empty.Add(x).Add(7);
        var b = a.Add(7);
        var c = a.Remove(8);
        return (b == a ? 1 : 0) + (a == c ? 2 : 0) + (a.Clear() == empty ? 4 : 0)
            + (a.Contains(7) ? 8 : 0) + (empty.IsEmpty ? 16 : 0) + a.Count
            + (a.TryGetValue(x, out var found) ? found : 0) + (a.TryGetValue(8, out var missed) ? -100 : missed);
    }

    public static int SortedSetFactories(int x)
    {
        int[] input = { x, 3, 7, -3, 7 };
        var a = ImmutableSortedSet.Create(x);
        var b = ImmutableSortedSet.Create<int>(input);
        var c = ImmutableSortedSet.CreateRange(input);
        var d = ImmutableSortedSet.Create<int>(new ReadOnlySpan<int>(input));
        var e = input.ToImmutableSortedSet();
        input[0] = 99;
        int hash = a.Count + b.Count + d.Count + e.Count;
        foreach (var value in c) hash = hash * 31 + value;
        return hash + (b.Contains(x) ? 8 : 0);
    }

    public static int SortedSetAlgebra(int x)
    {
        var a = ImmutableSortedSet.Create(x).Add(7);
        int[] values = {3, 7, -3, 7};
        var b = a.Union(values);
        var c = a.Intersect(values);
        var d = a.Except(values);
        var e = a.SymmetricExcept(values);
        return a.Count + 5 * b.Count + 31 * c.Count + 87 * d.Count + 131 * e.Count
            + (b.Overlaps(values) ? 1 : 0) + (a.SetEquals(values) ? 2 : 0)
            + (b.IsSupersetOf(values) ? 4 : 0) + (b.IsProperSupersetOf(values) ? 8 : 0)
            + (c.IsSubsetOf(values) ? 16 : 0) + (c.IsProperSubsetOf(values) ? 32 : 0);
    }

    public static int SortedBuilder(int x)
    {
        var s = ImmutableSortedSet.Create(x);
        var b = s.ToBuilder();
        int hash = b.ToImmutable() == s ? 1 : 0;
        if (b.Add(7)) hash += 2;
        if (b.Contains(7)) hash += 4;
        var snapshot = b.ToImmutable();
        if (snapshot == b.ToImmutable()) hash += 8;
        if (b.Remove(x)) hash += 16;
        if (b.TryGetValue(7, out var actual)) hash += actual;
        foreach (var value in b) hash = hash * 31 + value;
        b.Clear();
        return hash + b.Count + 17 * snapshot.Count + s.Count;
    }

    public static int SortedBuilderAlgebra(int x)
    {
        var b = ImmutableSortedSet.CreateBuilder<int>();
        int[] values = {3, 7, -3, 7};
        b.Add(x);
        b.UnionWith(values);
        int hash = (b.IsProperSupersetOf(values) ? 4 : 0) + (b.IsSupersetOf(values) ? 8 : 0);
        b.IntersectWith(values);
        hash += (b.IsSubsetOf(values) ? 16 : 0) + (b.IsProperSubsetOf(values) ? 32 : 0);
        hash += (b.SetEquals(values) ? 64 : 0) + (b.Overlaps(values) ? 128 : 0);
        b.ExceptWith(new[] { 7, x });
        b.SymmetricExceptWith(values);
        return hash + b.Count;
    }

    public static int SortedIterator(int x)
    {
        var s = ImmutableSortedSet.Create(x).Add(11);
        var it = s.GetEnumerator();
        int hash = 17;
        while (it.MoveNext()) hash = hash * 31 + it.Current;
        it.Reset();
        if (it.MoveNext()) hash += it.Current;
        it.Dispose();
        try { return it.MoveNext() ? 1 : 2; }
        catch (ObjectDisposedException) { return hash; }
    }

    public static int HashSetVersions(int x)
    {
        var empty = ImmutableHashSet.Create<int>();
        var a = empty.Add(x).Add(7);
        var b = a.Add(7);
        var c = a.Remove(8);
        return (b == a ? 1 : 0) + (a == c ? 2 : 0) + (a.Clear() == empty ? 4 : 0)
            + (a.Contains(7) ? 8 : 0) + (empty.IsEmpty ? 16 : 0) + a.Count
            + (a.TryGetValue(x, out var found) ? found : 0) + (a.TryGetValue(8, out var missed) ? -100 : missed);
    }

    public static int HashSetFactories(int x)
    {
        int[] input = { x, 3, 7, -3, 7 };
        var a = ImmutableHashSet.Create(x);
        var b = ImmutableHashSet.Create<int>(input);
        var c = ImmutableHashSet.CreateRange(input);
        var d = ImmutableHashSet.Create<int>(new ReadOnlySpan<int>(input));
        var e = input.ToImmutableHashSet();
        input[0] = 99;
        int hash = a.Count + b.Count + d.Count + e.Count;
        foreach (var value in c) hash = hash * 31 + value;
        return hash + (b.Contains(x) ? 8 : 0);
    }

    public static int HashSetAlgebra(int x)
    {
        var a = ImmutableHashSet.Create(x).Add(7);
        int[] values = {3, 7, -3, 7};
        var b = a.Union(values);
        var c = a.Intersect(values);
        var d = a.Except(values);
        var e = a.SymmetricExcept(values);
        return a.Count + 5 * b.Count + 31 * c.Count + 87 * d.Count + 131 * e.Count
            + (b.Overlaps(values) ? 1 : 0) + (a.SetEquals(values) ? 2 : 0)
            + (b.IsSupersetOf(values) ? 4 : 0) + (b.IsProperSupersetOf(values) ? 8 : 0)
            + (c.IsSubsetOf(values) ? 16 : 0) + (c.IsProperSubsetOf(values) ? 32 : 0);
    }

    public static int HashBuilder(int x)
    {
        var s = ImmutableHashSet.Create(x);
        var b = s.ToBuilder();
        int hash = b.ToImmutable() == s ? 1 : 0;
        if (b.Add(7)) hash += 2;
        if (b.Contains(7)) hash += 4;
        var snapshot = b.ToImmutable();
        if (snapshot == b.ToImmutable()) hash += 8;
        if (b.Remove(x)) hash += 16;
        if (b.TryGetValue(7, out var actual)) hash += actual;
        foreach (var value in b) hash = hash * 31 + value;
        b.Clear();
        return hash + b.Count + 17 * snapshot.Count + s.Count;
    }

    public static int HashBuilderAlgebra(int x)
    {
        var b = ImmutableHashSet.CreateBuilder<int>();
        int[] values = {3, 7, -3, 7};
        b.Add(x);
        b.UnionWith(values);
        int hash = (b.IsProperSupersetOf(values) ? 4 : 0) + (b.IsSupersetOf(values) ? 8 : 0);
        b.IntersectWith(values);
        hash += (b.IsSubsetOf(values) ? 16 : 0) + (b.IsProperSubsetOf(values) ? 32 : 0);
        hash += (b.SetEquals(values) ? 64 : 0) + (b.Overlaps(values) ? 128 : 0);
        b.ExceptWith(new[] { 7, x });
        b.SymmetricExceptWith(values);
        return hash + b.Count;
    }

    public static int HashIterator(int x)
    {
        var s = ImmutableHashSet.Create(x).Add(11);
        var it = s.GetEnumerator();
        int hash = 17;
        while (it.MoveNext()) hash = hash * 31 + it.Current;
        it.Reset();
        if (it.MoveNext()) hash += it.Current;
        it.Dispose();
        try { return it.MoveNext() ? 1 : 2; }
        catch (ObjectDisposedException) { return hash; }
    }

    public static int SortedIndices(int x)
    {
        var s = ImmutableSortedSet.Create(x).Add(7).Add(-7);
        var b = s.ToBuilder();
        return s.Min + 3 * s.Max + s.IndexOf(1) + 5 * s.IndexOf(x)
            + s[1] + b[1] + b.IndexOf(x) + b.Min + b.Max;
    }

    public static int SortedBounds(int x)
    {
        var s = ImmutableSortedSet.Create<int>();
        try { return s[x]; }
        catch (ArgumentOutOfRangeException) { return s.Min + s.Max + x; }
    }

    public static int SetInterface(int x)
    {
        IImmutableSet<int> s = ImmutableSortedSet.Create(x);
        var a = s.Add(3).Remove(4);
        var values = new[] { 3, 7, 7, x };
        var b = a.Union(values);
        var c = b.Except(values).Intersect(values).SymmetricExcept(values);
        return (b.Overlaps(values) ? 1 : 0) + (a.SetEquals(values) ? 2 : 0)
            + (b.IsSupersetOf(values) ? 4 : 0) + (b.IsProperSupersetOf(values) ? 8 : 0)
            + (c.IsSubsetOf(values) ? 16 : 0) + (c.IsProperSubsetOf(values) ? 32 : 0)
            + (a.TryGetValue(x, out var found) ? found : 0) + (c.Clear().Contains(x) ? 73 : 0);
    }

    public static int SortedComparer(int x)
    {
        var key = Comparer<int>.Default;
        int[] input = { 7, x, 8 };
        var a = ImmutableSortedSet.Create<int>(key);
        var b = ImmutableSortedSet.Create<int>(key, x);
        var c = ImmutableSortedSet.Create<int>(key, input);
        var d = ImmutableSortedSet.Create<int>(key, new ReadOnlySpan<int>(input));
        var e = ImmutableSortedSet.CreateRange(key, input);
        var f = input.ToImmutableSortedSet(key);
        var g = ImmutableSortedSet.CreateBuilder<int>(key);
        g.Add(x);
        var h = ImmutableSortedSet.ToImmutableSortedSet(g);
        return (a.IsEmpty ? 1 : 0) + (b.WithComparer(key) == b ? 2 : 0) + (c.KeyComparer == key ? 4 : 0)
            + (g.KeyComparer == key ? 8 : 0) + d.Count + e.Count + f.Count + h.Count;
    }

    public static int SortedBuilderIterator(int x)
    {
        var b = ImmutableSortedSet.Create(x).ToBuilder();
        var it = b.GetEnumerator();
        int hash = 11;
        if (it.MoveNext()) hash += it.Current;
        b.Add(7);
        try { if (!it.MoveNext()) hash += 17; }
        catch (InvalidOperationException) { hash += 19; }
        it.Dispose();
        return hash;
    }

    public static int SortedIdentity(int x)
    {
        var a = ImmutableSortedSet.Create(x);
        var b = a.Union(new[] { x });
        var c = a.Except(new[] { 99 });
        var d = a.Intersect(new[] { x });
        var e = a.SymmetricExcept(new int[0]);
        return (a == b ? 1 : 0) + (a == c ? 2 : 0) + (a == d ? 4 : 0) + (a == e ? 8 : 0);
    }

    public static int HashComparer(int x)
    {
        var key = EqualityComparer<int>.Default;
        int[] input = { 7, x, 8 };
        var a = ImmutableHashSet.Create<int>(key);
        var b = ImmutableHashSet.Create<int>(key, x);
        var c = ImmutableHashSet.Create<int>(key, input);
        var d = ImmutableHashSet.Create<int>(key, new ReadOnlySpan<int>(input));
        var e = ImmutableHashSet.CreateRange(key, input);
        var f = input.ToImmutableHashSet(key);
        var g = ImmutableHashSet.CreateBuilder<int>(key);
        g.Add(x);
        var h = ImmutableHashSet.ToImmutableHashSet(g);
        return (a.IsEmpty ? 1 : 0) + (b.WithComparer(key) == b ? 2 : 0) + (c.KeyComparer == key ? 4 : 0)
            + (g.KeyComparer == key ? 8 : 0) + d.Count + e.Count + f.Count + h.Count;
    }

    public static int HashBuilderIterator(int x)
    {
        var b = ImmutableHashSet.Create(x).ToBuilder();
        var it = b.GetEnumerator();
        int hash = 11;
        if (it.MoveNext()) hash += it.Current;
        b.Add(7);
        try { if (!it.MoveNext()) hash += 17; }
        catch (InvalidOperationException) { hash += 19; }
        it.Dispose();
        return hash;
    }

    public static int HashIdentity(int x)
    {
        var a = ImmutableHashSet.Create(x);
        var b = a.Union(new[] { x });
        var c = a.Except(new[] { 99 });
        var d = a.Intersect(new[] { x });
        var e = a.SymmetricExcept(new int[0]);
        return (a == b ? 1 : 0) + (a == c ? 2 : 0) + (a == d ? 4 : 0) + (a == e ? 8 : 0);
    }

    public static int NullContracts(int x)
    {
        IImmutableStack<int> stack = null;
        try { return stack.Pop(out int value).Peek() + value; }
        catch (ArgumentNullException) { x += 5; }
        var queue = ImmutableQueue.Create(x);
        try { return queue.Enqueue(x).Dequeue().Dequeue().Peek(); }
        catch (InvalidOperationException) { return x + 31; }
    }

    public static int SetSources(int x)
    {
        var a = ImmutableHashSet.Create(x).Add(1).Add(2);
        var b = ImmutableSortedSet.CreateRange(a);
        var c = ImmutableSortedSet.CreateRange(b);
        var d = b.Union(a);
        var e = a.Intersect(b);
        return (b == c ? 1 : 0) + (b == d ? 2 : 0) + (e == a ? 4 : 0)
            + (a.SetEquals(b) ? 8 : 0) + (b.Overlaps(a) ? 16 : 0);
    }

    public static int BuilderSnapshots(int x)
    {
        var a = ImmutableHashSet.Create(x);
        var b = a.ToBuilder();
        int hash = b.Add(x) ? 1 : 2;
        if (a == b.ToImmutable()) hash += 4;
        var old = b.GetEnumerator();
        if (!b.Remove(x + 1)) hash += 8;
        try { if (old.MoveNext()) hash += 16; }
        catch (InvalidOperationException) { hash += 32; }
        old.Dispose();
        return hash + (a == b.ToImmutable() ? 64 : 0);
    }

    public static int SequenceIdentity(int x)
    {
        var s = ImmutableStack.Create(x).Push(x + 1);
        var t = s.Pop();
        var q = ImmutableQueue.Create(x).Enqueue(7);
        var u = q.Dequeue();
        return (ReferenceEquals(s.Pop(), t) ? 1 : 0) + (ReferenceEquals(q.Dequeue(), u) ? 2 : 0)
            + (ReferenceEquals(s.Clear(), t.Clear()) ? 4 : 0) + (ReferenceEquals(s, null) ? 8 : 0);
    }

    public static int QueueIterator(int x)
    {
        var a = ImmutableQueue.Create(x).Enqueue(13);
        var it = a.GetEnumerator();
        int result = 0;
        try { result = it.Current; }
        catch (InvalidOperationException) { result = 11; }
        while (it.MoveNext()) result = result * 31 + it.Current;
        try { return it.Current; }
        catch (InvalidOperationException) { return result; }
    }

    public static int SourceSnapshots(int x)
    {
        var source = new List<int> {x, 7, 7};
        var stack = ImmutableStack.CreateRange(source);
        var queue = ImmutableQueue.CreateRange(source);
        source.Clear();
        int hash = 0;
        foreach (int value in stack) hash = hash * 31 + value;
        foreach (int value in queue) hash = hash * 31 + value;
        return hash;
    }
}
