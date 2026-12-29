#if GC_FIELD_COPIES
using System;
using System.Runtime.CompilerServices;

internal static class FieldCopies
{
    private sealed class Node(int id)
    {
        public int Id = id;
        public Node? Peer;
    }

    private struct Entry
    {
        public Node? First;
        public int Tag;
        public Node? Second;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Entry[] Populate(WeakReference[] watched)
    {
        var values = new Entry[5];
        for (int i = 0; i < values.Length; ++i)
        {
            var first = new Node(2 * i + 1);
            var second = new Node(2 * i + 2);
            first.Peer = first;
            second.Peer = second;
            values[i] = new Entry { First = first, Tag = ~i, Second = second };
            watched[2 * i] = new WeakReference(first);
            watched[2 * i + 1] = new WeakReference(second);
        }
        return values;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Move(Entry[] values, int src, int dst, int count)
    {
        values.AsSpan(src, count).CopyTo(values.AsSpan(dst, count));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Observe(ref Entry first, WeakReference[] watched)
    {
        GC.Collect(GC.MaxGeneration, GCCollectionMode.Forced, true, true);
        var entries = System.Runtime.InteropServices.MemoryMarshal.CreateSpan(ref first, 5);
        foreach (var e in entries)
            Console.Write($"{e.First!.Id}/{e.Tag}/{e.Second!.Id} ");
        foreach (var w in watched) Console.Write(w.IsAlive ? '1' : '0');
        Console.WriteLine();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Run(WeakReference[] watched, int src, int dst, int count)
    {
        var entries = Populate(watched);
        Move(entries, src, dst, count);
        Observe(ref entries[0], watched);
    }

    private static void Main()
    {
        for (int count = 0; count <= 5; ++count)
            for (int src = 0; src <= 5 - count; ++src)
                for (int dst = 0; dst <= 5 - count; ++dst)
                {
                    var watched = new WeakReference[10];
                    Run(watched, src, dst, count);
                    GC.Collect(GC.MaxGeneration, GCCollectionMode.Forced, true, true);
                    foreach (var w in watched) Console.Write(w.IsAlive ? '1' : '0');
                    Console.WriteLine();
                }
    }
}
#endif
