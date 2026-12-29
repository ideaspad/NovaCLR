using System;
using System.Runtime.InteropServices;

public static class Array29Cases
{
    private static int Observe(ArraySegment<int> view)
    {
        int hash = 17;
        for (int i = 0; i < view.Count; ++i)
            hash = unchecked(hash * 31 + view[i]);
        return hash;
    }

    public static int AliasedShortSort(int x)
    {
        int[] values = new int[6];
        for (int i = 0; i < values.Length; ++i) values[i] = x ^ (6 - i);
        var view = new ArraySegment<int>(values, 1, 4);
        Array.Sort<int, int>(values, view.Array, view.Offset, 2);
        int hash = Observe(view);
        Array.Sort((Array)values, view.Array, view.Offset, 3);
        hash = unchecked(hash * 31 + Observe(view));
        Array.Sort<int, int>(view.Array, values, view.Offset, view.Count, null);
        return unchecked(hash * 31 + Observe(new ArraySegment<int>(values)));
    }

    public static int AliasedInsertion(int x)
    {
        int[] keys = new int[16];
        var view = new ArraySegment<int>(keys);
        for (int i = 0; i < keys.Length; ++i) view[i] = (i * 5 % 9) ^ x;
        Array.Sort((Array)keys, view.Array);
        return Observe(view);
    }

    public static int AliasedPartition(int x)
    {
        int[] keys = new int[20];
        var view = new ArraySegment<int>(keys, 1, 18);
        keys[0] = x;
        keys[19] = ~x;
        for (int i = 0; i < view.Count; ++i) view[i] = view.Count - i;
        Array.Sort<int, int>(keys, view.Array, view.Offset, view.Count);
        return Observe(new ArraySegment<int>(keys));
    }

    public static int AliasedPartitionFailure(int x)
    {
        int[] keys = new int[17];
        for (int i = 0; i < keys.Length; ++i) keys[i] = keys.Length - i;
        var view = new ArraySegment<int>(keys);
        try { Array.Sort((Array)keys, view.Array, null); }
        catch (ArgumentException) { x ^= 1; }
        try { Array.Sort<int, int>(view.Array, keys); }
        catch (ArgumentException) { x ^= 2; }
        return x ^ Observe(view);
    }

    public static int AliasedMemorySort(int x)
    {
        int[] keys = new int[12];
        for (int i = 0; i < keys.Length; ++i) keys[i] = i * 5 ^ x;
        ReadOnlyMemory<int> view = keys;
        if (!MemoryMarshal.TryGetArray(view.Slice(1, 9).Slice(2, 6), out ArraySegment<int> segment))
            return -1;
        int[] snapshot = segment.ToArray();
        GC.Collect();
        Array.Sort<int, int>(keys, segment.Array, segment.Offset, segment.Count);
        int hash = Observe(segment);
        segment.Slice(0, 4).CopyTo(segment.Slice(2));
        return unchecked(hash * 31 + Observe(new ArraySegment<int>(snapshot)) + view.Span[7]);
    }
}