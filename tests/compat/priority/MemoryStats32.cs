using System;
using System.Runtime.CompilerServices;

public static class MemoryStats32Cases
{
    public static int Snapshot(int x)
    {
        var array = new int[80 + (x & 31)];
        GC.Collect(2, GCCollectionMode.Forced, true);
        var first = GC.GetGCMemoryInfo();
        long index = first.Index;
        long heap = first.HeapSizeBytes;
        int result = first.Generation == GC.MaxGeneration && index > 0 ? 1 : 0;
        if (!first.Concurrent && heap >= array.Length * sizeof(int)) result |= 2;
        GC.Collect(0, GCCollectionMode.Forced, true);
        var second = GC.GetGCMemoryInfo(GCKind.Any);
        if (second.Index > index && second.Generation == 0) result |= 4;
        if (first.Index == index && first.HeapSizeBytes == heap) result |= 8;
        GC.KeepAlive(array);
        return x ^ result;
    }

    public static int SeparateKinds(int x)
    {
        GC.Collect(2, GCCollectionMode.Forced, true);
        var full = GC.GetGCMemoryInfo(GCKind.FullBlocking);
        GC.Collect(1, GCCollectionMode.Forced, true);
        var shortGc = GC.GetGCMemoryInfo(GCKind.Ephemeral);
        var sameFull = GC.GetGCMemoryInfo(GCKind.FullBlocking);
        int result = full.Index > 0 && full.Index == sameFull.Index ? 1 : 0;
        if (shortGc.Generation == 1 && shortGc.Index > full.Index) result |= 2;
        if (shortGc.Index == GC.GetGCMemoryInfo().Index) result |= 4;
        return x ^ result;
    }

    public static int InvalidKind(int x)
    {
        int result = 0;
        try { _ = GC.GetGCMemoryInfo((GCKind)(-1)); }
        catch (ArgumentOutOfRangeException) { result += 13; }
        try { _ = GC.GetGCMemoryInfo((GCKind)4); }
        catch (ArgumentOutOfRangeException) { result += 17; }
        return x ^ result;
    }

    public static int PhysicalBounds(int x)
    {
        var live = new int[64 + (x & 15)];
        GC.Collect(2, GCCollectionMode.Forced, true);
        var info = GC.GetGCMemoryInfo();
        int result = info.FragmentedBytes >= 0 && info.FragmentedBytes <= info.HeapSizeBytes ? 1 : 0;
        if (info.TotalCommittedBytes >= info.HeapSizeBytes && info.TotalAvailableMemoryBytes > 0) result |= 2;
        if (info.PromotedBytes >= live.Length * 4L) result |= 4;
        if (info.FinalizationPendingCount >= 0 && info.PinnedObjectsCount >= 0) result |= 8;
        if (info.PauseTimePercentage >= 0 && info.PauseTimePercentage <= 100) result |= 16;
        GC.KeepAlive(live);
        return x ^ result;
    }

    public static int GenerationSizes(int x)
    {
        var array = new int[512 + (x & 31)];
        GC.Collect(0, GCCollectionMode.Forced, true);
        var report = GC.GetGCMemoryInfo();
        var ages = report.GenerationInfo;
        int result = ages.Length == GC.MaxGeneration + 3 && !ages.IsEmpty ? 1 : 0;
        long total = 0;
        int nonNegative = 1;
        for (int i = 0; i < ages.Length; ++i)
        {
            var current = ages[i];
            if (current.SizeBeforeBytes < 0 || current.FragmentationBeforeBytes < 0 ||
                current.SizeAfterBytes < 0 || current.FragmentationAfterBytes < 0)
                nonNegative = 0;
            total += current.SizeAfterBytes;
        }
        if (total == report.HeapSizeBytes) result |= 2;
        if (ages[0].SizeBeforeBytes >= array.Length * 4L) result |= 4;
        GC.KeepAlive(array);
        return x ^ result ^ (nonNegative << 4);
    }

    public static int ReadOnlySnapshot(int x)
    {
        var live = new int[123 + (x & 7)];
        GC.Collect(0);
        var report = GC.GetGCMemoryInfo();
        var ages = report.GenerationInfo;
        long held = ages[0].SizeBeforeBytes;
        var before = ages[1];
        GC.Collect(1);
        int result = before.SizeAfterBytes == ages[1].SizeAfterBytes ? 1 : 0;
        if (held == report.GenerationInfo[0].SizeBeforeBytes) result |= 2;
        try { _ = ages[-1].SizeBeforeBytes; }
        catch (IndexOutOfRangeException) { result |= 4; }
        try { _ = ages[ages.Length].SizeAfterBytes; }
        catch (IndexOutOfRangeException) { result |= 8; }
        GC.KeepAlive(live);
        return x ^ result;
    }

    public static int Pauses(int x)
    {
        var before = GC.GetTotalPauseDuration();
        GC.Collect(2, GCCollectionMode.Forced, true);
        var pauses = GC.GetGCMemoryInfo().PauseDurations;
        var first = pauses[0];
        int result = pauses.Length == 2 && !pauses.IsEmpty ? 1 : 0;
        if (first.Ticks >= 0 && pauses[1].Ticks >= 0) result |= 2;
        if (GC.GetTotalPauseDuration().Ticks >= before.Ticks) result |= 4;
        try { _ = pauses[pauses.Length].Ticks; }
        catch (IndexOutOfRangeException) { result |= 8; }
        return x ^ result;
    }

    public static int Defaults(int x)
    {
        GCMemoryInfo report = default;
        GCGenerationInfo generation = default;
        int result = generation.SizeBeforeBytes == 0 && generation.SizeAfterBytes == 0 ? 1 : 0;
        try { _ = report.Index; }
        catch (NullReferenceException) { result |= 2; }
        return x ^ result;
    }

    private sealed class Pending { ~Pending() { } }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void QueueFinalizer() { _ = new Pending(); }

    public static int FinalizerAccounting(int x)
    {
        QueueFinalizer();
        GC.Collect();
        var snapshot = GC.GetGCMemoryInfo();
        GC.WaitForPendingFinalizers();
        return snapshot.FinalizationPendingCount > 0 ? x ^ 31 : x;
    }

    public static int DistinctSnapshots(int x)
    {
        var live = new int[32 + (x & 15)];
        GC.Collect();
        var full = GC.GetGCMemoryInfo(GCKind.FullBlocking);
        bool compacted = full.Compacted;
        long saved = full.Index;
        long oldSize = full.HeapSizeBytes;
        long priorBackground = GC.GetGCMemoryInfo(GCKind.Background).Index;
        for (int i = 0; i < 4; ++i)
        {
            GC.Collect(i & 1);
            var current = GC.GetGCMemoryInfo();
            if (current.Index <= saved || current.Concurrent) return 2;
        }
        GC.KeepAlive(live);
        if (full.Index != saved || full.Compacted != compacted || full.HeapSizeBytes != oldSize) return 4;
        return GC.GetGCMemoryInfo(GCKind.Background).Index >= priorBackground ? (x ^ 41) : 8;
    }

    public static int Views(int x)
    {
        ReadOnlySpan<GCGenerationInfo> empty = default;
        ReadOnlySpan<TimeSpan> none = default;
        int flags = empty.IsEmpty && none.IsEmpty ? 1 : 0;
        try { _ = empty[0].SizeAfterBytes; }
        catch (IndexOutOfRangeException) { flags |= 2; }
        try { _ = none[0].Ticks; }
        catch (IndexOutOfRangeException) { flags |= 4; }
        return x ^ flags;
    }
}
