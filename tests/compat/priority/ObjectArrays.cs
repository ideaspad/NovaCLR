#nullable disable
using System;
using System.Runtime.CompilerServices;

internal sealed class ObjectArrayNode
{
    internal static int Runs;
    internal static int Last;
    internal readonly int Payload;

    internal ObjectArrayNode(int value) => Payload = value;

    ~ObjectArrayNode()
    {
        ++Runs;
        Last = Payload;
    }
}

public static class ObjectArrayCases
{
    public static int EmptyAndZeroed(int x)
    {
        var values = new object[x & 3];
        for (int i = 0; i < values.Length; ++i)
            if (values[i] != null) return -1;
        return values.Length;
    }

    public static int BoxedIdentity(int x)
    {
        var entries = new object[] { x, null, x };
        entries[1] = entries[0];
        GC.Collect();
        if (!object.ReferenceEquals(entries[0], entries[1])) return 1;
        if (object.ReferenceEquals(entries[0], entries[2])) return 2;
        entries[0] = null;
        GC.Collect();
        return (int)entries[1] ^ 31;
    }

    public static int Mixed(int x)
    {
        var entries = new object[] { new object(), "left", x };
        object original = entries[0];
        entries[0] = entries[1];
        entries[1] = entries[2];
        entries[2] = original;
        GC.Collect();
        if (!object.ReferenceEquals(original, entries[2])) return 1;
        return ((string)entries[0]).Length ^ (int)entries[1];
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static object[] Make(int x)
    {
        var array = new int[1];
        array[0] = x;
        return new object[] { array, x ^ 37 };
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadAfterCollection(object[] entries)
    {
        GC.Collect();
        return ((int[])entries[0])[0] ^ ((int)entries[1] & 3);
    }

    public static int ReturnedArray(int x) => ReadAfterCollection(Make(x));

    public static int PromoteContents(int x)
    {
        var entries = new object[2];
        GC.Collect(0);
        GC.Collect(1);
        entries[0] = x;
        entries[1] = new int[1];
        GC.Collect(0);
        int first = GC.GetGeneration(entries[0]);
        int second = GC.GetGeneration(entries[1]);
        GC.Collect(1);
        return (int)entries[0] ^ first ^ (second << 3) ^
               (GC.GetGeneration(entries[0]) << 6) ^ (GC.GetGeneration(entries[1]) << 9);
    }

    public static int CollectionDeltas(int x)
    {
        int before0 = GC.CollectionCount(0);
        int before1 = GC.CollectionCount(1);
        int before2 = GC.CollectionCount(2);
        GC.Collect(x & 3);
        return (GC.CollectionCount(0) - before0) | ((GC.CollectionCount(1) - before1) << 4) |
               ((GC.CollectionCount(2) - before2) << 8) | (GC.MaxGeneration << 12);
    }

    public static int InvalidGeneration(int x)
    {
        int result = GC.CollectionCount(int.MaxValue);
        try { GC.Collect(x | int.MinValue); }
        catch (ArgumentOutOfRangeException) { result |= 1; }
        try { result ^= GC.CollectionCount(x | int.MinValue); }
        catch (ArgumentOutOfRangeException) { result |= 2; }
        try { result ^= GC.GetGeneration((object)null); }
        catch (ArgumentNullException) { result |= 4; }
        return result;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Install(object[] values, int x)
    {
        values[0] = new ObjectArrayNode(x);
        values[1] = values[0];
    }

    private static void Drain()
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadPayload(object[] values) => ((ObjectArrayNode)values[1]).Payload;

    public static int LastEdge(int x)
    {
        Drain();
        ObjectArrayNode.Runs = 0;
        var values = new object[2];
        Install(values, x);
        values[0] = "cleared";
        Drain();
        if (ObjectArrayNode.Runs != 0 || ReadPayload(values) != x) return 1;
        values[1] = null;
        Drain();
        if (ObjectArrayNode.Runs != 1) return 2;
        return ObjectArrayNode.Last ^ ((string)values[0]).Length;
    }

    public static int ReadBounds(int x)
    {
        var entries = new object[] { 1 };
        try { return (int)entries[x < 0 ? -1 : 1]; }
        catch (IndexOutOfRangeException) { return x ^ 11; }
    }

    public static int WriteBounds(int x)
    {
        var entries = new object[] { x };
        try { entries[x < 0 ? -1 : 1] = 17; }
        catch (IndexOutOfRangeException) { return (int)entries[0]; }
        return -1;
    }

    public static int NegativeLength(int x)
    {
        try { return new object[x | int.MinValue].Length; }
        catch (OverflowException) { return x ^ 19; }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int WriteNull(object[] values, int x)
    {
        values[0] = x;
        return 0;
    }

    public static int NullReceiver(int x)
    {
        try { return WriteNull(null, x); }
        catch (NullReferenceException) { return x ^ 7; }
    }
}
