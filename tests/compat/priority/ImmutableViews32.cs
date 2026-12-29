using System;
using System.Collections.Immutable;
using System.Runtime.InteropServices;

public static class ImmutableViews32Cases
{
    public static int FrozenEdit(int x)
    {
        var original = ImmutableArray.Create(42, x, 19, -11);
        int i = x & 3;
        var changed = original.SetItem(i, x ^ 31);
        var a = original.AsSpan();
        var b = changed.AsSpan();
        return a[i] * 3 + b[i] + a[0] + b[3] + a.Length;
    }

    public static int Window(int x)
    {
        var original = ImmutableArray.Create(x, 17, -2, x + 1);
        var part = original.AsSpan(1, 3);
        var inner = part.Slice(x & 1, 2);
        return part[0] + inner[0] * 5 + inner[1] + original.AsSpan(4, 0).Length;
    }

    public static int Range(int x)
    {
        var original = ImmutableArray.Create(1, x, 3, 4);
        var pair = original.AsSpan(1..^1);
        var last = original.AsSpan(^1..);
        return pair[0] + pair[1] * 5 + last[0] + original.AsSpan(..).Length;
    }

    public static int Memory(int x)
    {
        var source = ImmutableArray.Create(1, x, x + 2, 42);
        var memory = source.AsMemory().Slice(1, 2);
        var view = memory.Span;
        GC.Collect();
        return memory.Length + view[0] * 3 + view[1] + memory.ToArray()[1];
    }

    public static int ReadOnlyReference(int x)
    {
        var source = ImmutableArray.Create(x, 3, 7);
        ref readonly int entry = ref source.ItemRef(0);
        int copy = source.ItemRef(2);
        var next = source.SetItem(0, x + 11);
        GC.Collect();
        return entry * 3 + copy + next.ItemRef(0);
    }

    public static int SourceIsolation(int x)
    {
        int[] a = { 2, x, 7 };
        var first = ImmutableArray.CreateRange(a);
        var before = first.AsSpan();
        a[0] = 77;
        var builder = first.ToBuilder();
        builder[1] = x + 1;
        var second = builder.ToImmutable();
        var after = second.AsSpan();
        builder[1] = x + 2;
        GC.Collect();
        return before[0] + before[1] * 3 + after[1] * 7 + builder[1];
    }

    public static int BuilderMove(int x)
    {
        var b = ImmutableArray.CreateBuilder<int>(2);
        b.Add(4);
        b.Add(x);
        var m = b.MoveToImmutable().AsMemory();
        b.Add(12);
        b.Add(9);
        var first = m.Span;
        GC.Collect();
        return first[0] + first[1] + b[0] * 7 + b.Count;
    }

    public static int CopyAndRecreate(int x)
    {
        var source = ImmutableArray.Create(2, x, 6, 1);
        int[] target = new int[6];
        source.AsSpan().CopyTo(target.AsSpan(2));
        var copy = ImmutableArray.Create(source.AsSpan(1, 3));
        target[3] = 8;
        return copy[0] + copy[1] * 10 + target[2] + target[3];
    }

    public static int MemoryIdentity(int x)
    {
        var source = ImmutableArray.Create(x, 5, 6);
        var alias = source;
        var edit = source.SetItem(0, x + 1);
        var a = source.AsMemory();
        var b = alias.AsMemory();
        var c = edit.AsMemory();
        return x + (a.Equals(b) ? 1 : 0) + (a.Equals(c) ? 10 : 0)
             + (a.Slice(1).Equals(b.Slice(1)) ? 100 : 0);
    }

    public static int EmptyAndDefault(int x)
    {
        ImmutableArray<int> missing = default;
        var empty = ImmutableArray.Create<int>();
        int result = missing.AsSpan().Length + missing.AsMemory().Length
                   + empty.AsSpan().Length + empty.AsMemory().Length;
        if (missing.AsMemory().Equals(empty.AsMemory())) result += 1;
        try { result += missing.AsSpan(0, 0).Length; } catch (NullReferenceException) { result += 2; }
        try { result += missing.AsSpan(..).Length; } catch (NullReferenceException) { result += 4; }
        try { result += missing.ItemRef(0); } catch (NullReferenceException) { result += 8; }
        return result + x;
    }

    public static int InvalidRange(int x)
    {
        var a = ImmutableArray.Create(x, 1);
        int n = 0;
        try { n += a.AsSpan(-1, 0).Length; } catch (ArgumentOutOfRangeException) { n += 1; }
        try { n += a.AsSpan(2, 1).Length; } catch (ArgumentOutOfRangeException) { n += 2; }
        try { n += a.AsSpan(1, -2).Length; } catch (ArgumentOutOfRangeException) { n += 4; }
        try { n += a.AsSpan(^1..0).Length; } catch (ArgumentOutOfRangeException) { n += 8; }
        try { n += a.ItemRef(-1); } catch (IndexOutOfRangeException) { n += 16; }
        return n + x;
    }

    public static int RetainedAfterCollect(int x)
    {
        var first = ImmutableArray.Create(x, 10, 9);
        var a = first.AsMemory();
        var b = first.AsSpan(1, 2);
        GC.Collect();
        var next = ImmutableArray.Create(3, 4, 8);
        var c = next.AsSpan();
        GC.Collect();
        return a.Span[0] + b[0] + c[2] + first.AsSpan()[1];
    }

    public static int ArrayAlias(int x)
    {
        var original = ImmutableArray.Create(2, x, 9);
        var memory = original.AsMemory();
        var span = original.AsSpan();
        ref readonly int item = ref original.ItemRef(1);
        if (!MemoryMarshal.TryGetArray(memory.Slice(1), out var segment)) return -100;
        if (!MemoryMarshal.TryGetArray(memory, out var full)) return -200;
        if (full.Array != segment.Array) return -300;
        int n = segment.Offset + segment.Count;
        GC.Collect();
        segment.Array[segment.Offset] = x + 17;
        var copy = original.ToBuilder();
        var iter = original.GetEnumerator();
        iter.MoveNext();
        iter.MoveNext();
        return n + span[1] + original[1] + item + copy[1] + iter.Current + memory.Span[1];
    }

    public static int DefaultWindows(int x)
    {
        ImmutableArray<int> missing = default;
        int result = x;
        try { result += missing.AsSpan(0, 1).Length; }
        catch (ArgumentOutOfRangeException) { result += 1; }
        catch (NullReferenceException) { result += 2; }
        try { result += missing.AsSpan(0..0).Length; }
        catch (ArgumentOutOfRangeException) { result += 4; }
        catch (NullReferenceException) { result += 8; }
        try { result += missing.AsSpan(-1, 0).Length; }
        catch (ArgumentOutOfRangeException) { result += 16; }
        catch (NullReferenceException) { result += 32; }
        return result;
    }

    public static int SliceRetention(int x)
    {
        var a = ImmutableArray.Create(2, 3, x);
        int n = 0;
        for (int i = 0; i < 20; ++i)
        {
            var b = a.AsSpan(1, 2);
            n += b[1] + b[0];
            if (i == 11) GC.Collect();
        }
        return n;
    }

    public static int MarshalRoundTrip(int x)
    {
        int[] source = { 11, 22, x };
        var array = ImmutableCollectionsMarshal.AsImmutableArray(source);
        var again = ImmutableCollectionsMarshal.AsImmutableArray(source);
        var back = ImmutableCollectionsMarshal.AsArray(array);
        int n = (array == again ? 1 : 0) + (source == back ? 2 : 0);
        back[1] = x + 19;
        var copy = array.SetItem(2, x + 7);
        source[1] = x + 31;
        GC.Collect();
        return n + array[1] + copy[1] + array.AsSpan()[1] + again.ItemRef(1);
    }

    public static int MarshalFrozen(int x)
    {
        var source = ImmutableArray.Create(3, x, 8);
        var raw = ImmutableCollectionsMarshal.AsArray(source);
        var again = ImmutableCollectionsMarshal.AsImmutableArray(raw);
        var view = source.AsSpan();
        raw[1] = 41;
        var builder = ImmutableArray.CreateBuilder<int>();
        builder.AddRange(source);
        return (source == again ? 2 : 0) + builder[1] + view[1] + again[1] + x;
    }

    public static int MarshalEmpty(int x)
    {
        ImmutableArray<int> empty = ImmutableArray.Create<int>();
        int[] own = new int[0];
        var zero = ImmutableCollectionsMarshal.AsImmutableArray(own);
        var missing = ImmutableCollectionsMarshal.AsImmutableArray<int>(null);
        return x + (zero == empty ? 1 : 0) + (zero.IsDefault ? 2 : 0) + (missing.IsDefault ? 4 : 0)
            + (ImmutableCollectionsMarshal.AsArray(missing) == null ? 8 : 0)
            + (ImmutableCollectionsMarshal.AsArray(zero) == own ? 16 : 0);
    }

    public static int StaticEmpty(int x)
    {
        var a = ImmutableArray<int>.Empty;
        var b = ImmutableArray.Create<int>();
        var c = ImmutableArray.Create(x).Clear();
        int n = (a == b ? 1 : 0) + (a == c ? 2 : 0) + (a.IsDefault ? 4 : 0);
        if (ImmutableArray<int>.Empty.AsMemory().Equals(b.AsMemory())) n += 8;
        if (ImmutableArray<int>.Empty.AsSpan().IsEmpty) n += 16;
        return n + a.Add(x)[0];
    }

    public static int StaticEmptyReferences(int x)
    {
        var original = ImmutableArray<int>.Empty;
        var raw = ImmutableCollectionsMarshal.AsArray(original);
        var wrapped = ImmutableCollectionsMarshal.AsImmutableArray(raw);
        GC.Collect();
        return x + (raw == Array.Empty<int>() ? 1 : 0) + (wrapped == original ? 2 : 0)
            + (ImmutableArray<int>.Empty.IsEmpty ? 4 : 0);
    }
}
