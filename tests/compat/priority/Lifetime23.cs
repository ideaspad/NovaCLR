using System;

public static class Lifetime23Cases
{
    public static int Collections(int x)
    {
        var data = new int[7];
        data[3] = x;
        int before = GC.CollectionCount(0);
        GC.Collect(0, GCCollectionMode.Forced);
        int second = GC.CollectionCount(0);
        GC.Collect(1, GCCollectionMode.Default, true);
        int third = GC.CollectionCount(0);
        GC.Collect(GC.MaxGeneration, GCCollectionMode.Forced, true, true);
        GC.Collect(0, GCCollectionMode.Optimized, false);
        if (second <= before || third <= second || GC.CollectionCount(0) <= third) return 0;
        return data[3] ^ 907;
    }

    public static int InvalidCollections(int x)
    {
        int seen = 0;
        try { GC.Collect(0, (GCCollectionMode)4); }
        catch (ArgumentOutOfRangeException) { seen += 1; }
        try { GC.Collect(-1, GCCollectionMode.Forced, true); }
        catch (ArgumentOutOfRangeException) { seen += 2; }
        try { GC.Collect(0, (GCCollectionMode)(-1), true, false); }
        catch (ArgumentOutOfRangeException) { seen += 4; }
        return x ^ seen;
    }

    public static int AggressiveConstraints(int x)
    {
        int seen = 0;
        try { GC.Collect(0, GCCollectionMode.Aggressive, true, true); }
        catch (ArgumentException) { seen += 1; }
        try { GC.Collect(GC.MaxGeneration, GCCollectionMode.Aggressive, false, true); }
        catch (ArgumentException) { seen += 2; }
        try { GC.Collect(GC.MaxGeneration, GCCollectionMode.Aggressive, true, false); }
        catch (ArgumentException) { seen += 4; }
        return x ^ seen;
    }

    public static int AllocationCounters(int x)
    {
        long total = GC.GetTotalAllocatedBytes(true);
        long current = GC.GetAllocatedBytesForCurrentThread();
        var data = new int[256 + (x & 31)];
        data[4] = x;
        long threadDelta = GC.GetAllocatedBytesForCurrentThread() - current;
        long allDelta = GC.GetTotalAllocatedBytes(true) - total;
        long minimum = 4L * data.Length;
        if (threadDelta < minimum || allDelta < minimum) return 0;
        int value = data[4] ^ 719;
        GC.KeepAlive(data);
        return value;
    }

    public static int Memory(int x)
    {
        var data = new int[256];
        data[4] = x;
        long first = GC.GetTotalMemory(false);
        long second = GC.GetTotalMemory(true);
        if (first < 1024 || second < 1024 || GC.GetTotalAllocatedBytes(false) < 1024) return 0;
        return data[4] ^ 787;
    }

    public static int Pressure(int x)
    {
        long amount = 256L + (x & 31);
        GC.AddMemoryPressure(amount);
        GC.Collect(1, GCCollectionMode.Optimized);
        GC.RemoveMemoryPressure(amount);
        int seen = 0;
        try { GC.AddMemoryPressure(0); }
        catch (ArgumentOutOfRangeException) { seen += 1; }
        try { GC.RemoveMemoryPressure(-1); }
        catch (ArgumentOutOfRangeException) { seen += 2; }
        return x ^ seen;
    }

    public static int InvalidRegions(int x)
    {
        int seen = 0;
        try { GC.TryStartNoGCRegion(0L); }
        catch (ArgumentOutOfRangeException) { seen += 1; }
        try { GC.TryStartNoGCRegion(-1L, true); }
        catch (ArgumentOutOfRangeException) { seen += 2; }
        try { GC.TryStartNoGCRegion(1000L, 0L); }
        catch (ArgumentOutOfRangeException) { seen += 4; }
        try { GC.TryStartNoGCRegion(1000L, 1001L, true); }
        catch (ArgumentOutOfRangeException) { seen += 8; }
        try { GC.EndNoGCRegion(); }
        catch (InvalidOperationException) { seen += 16; }
        return x ^ seen;
    }

    public static int SmallRegion(int x)
    {
        if (!GC.TryStartNoGCRegion(1024L * 1024L)) return 0;
        int[] data = new int[256];
        data[127] = x;
        GC.EndNoGCRegion();
        int seen = 0;
        try { GC.EndNoGCRegion(); }
        catch (InvalidOperationException) { seen = 119; }
        return data[127] ^ seen;
    }

    public static int CheckNested(int x) {
        int saved = 0;
        if (GC.TryStartNoGCRegion(1048576, 65536, true)) {
            try { GC.TryStartNoGCRegion(1048576); }
            catch (InvalidOperationException) { saved += 7; }
            try { GC.EndNoGCRegion(); }
            catch (InvalidOperationException) { saved += 256; }
        }
        return x ^ saved;
    }

    public static int CheckInterrupted(int x) {
        int saved = 0;
        if (GC.TryStartNoGCRegion(1048576, true)) {
            GC.Collect(0, GCCollectionMode.Forced);
            try { GC.EndNoGCRegion(); }
            catch (InvalidOperationException) { saved += 15; }
        }
        return x ^ saved;
    }

    public static int ExplicitLoh(int x) {
        if (!GC.TryStartNoGCRegion(1048576, 65536)) return 0;
        int[] val = new int[100];
        val[44] = x;
        GC.EndNoGCRegion();
        return val[44] ^ 117;
    }
}