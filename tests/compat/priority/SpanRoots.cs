#nullable disable
using System;
using System.Runtime.CompilerServices;

internal sealed class SpanRootNode
{
    internal static int Runs;
    internal static int Last;
    internal readonly int Payload;

    internal SpanRootNode(int value) => Payload = value;

    ~SpanRootNode()
    {
        ++Runs;
        Last = Payload;
    }
}

public static class SpanRootCases
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static object[] Backing(int x) => new object[] { null, x, "ok", x ^ 31 };

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Drain()
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
    }

    public static int OnlyView(int x)
    {
        ReadOnlySpan<object> view = new ReadOnlySpan<object>(Backing(x), 1, 3);
        GC.Collect(0);
        GC.Collect(1);
        GC.Collect();
        return (int)view[0] ^ ((string)view[1]).Length ^ ((int)view[2] & 7);
    }

    public static int OnlyAddress(int x)
    {
        ReadOnlySpan<object> view = Backing(x);
        ref readonly object item = ref view[1];
        view = ReadOnlySpan<object>.Empty;
        GC.Collect();
        return (int)item ^ view.Length;
    }

    public static int PinnableAddress(int x)
    {
        ReadOnlySpan<object> view = new ReadOnlySpan<object>(Backing(x), 3, 1);
        ref readonly object item = ref view.GetPinnableReference();
        view = ReadOnlySpan<object>.Empty;
        GC.Collect(0);
        GC.Collect();
        return (int)item ^ view.Length;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static object[] Finalizable(int x) => new object[] { new SpanRootNode(x), x ^ 17 };

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int SliceAndCollect(int x)
    {
        // GC traces the entire backing array, including the node outside
        // the slice. The missing caller array slot must not lose that edge.
        ReadOnlySpan<object> tail = new ReadOnlySpan<object>(Finalizable(x), 1, 1);
        Drain();
        if (SpanRootNode.Runs != 0) return -1;
        return (int)tail[0];
    }

    public static int OutsideSlice(int x)
    {
        Drain();
        SpanRootNode.Runs = 0;
        int item = SliceAndCollect(x);
        Drain();
        if (SpanRootNode.Runs != 1 || SpanRootNode.Last != x) return -2;
        return item;
    }

    public static int EmptyAndBounds(int x)
    {
        ReadOnlySpan<object> tail = new ReadOnlySpan<object>(Backing(x), 4, 0);
        ReadOnlySpan<object> empty = (object[])null;
        GC.Collect();
        if (!tail.IsEmpty || !empty.IsEmpty || tail == empty) return -1;
        int result = 0;
        try { _ = tail[x & 1]; }
        catch (IndexOutOfRangeException) { result |= 1; }
        try { _ = empty.Slice(1); }
        catch (ArgumentOutOfRangeException) { result |= 2; }
        return x ^ result;
    }
}
