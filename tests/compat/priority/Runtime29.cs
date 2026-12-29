using System;
using System.Runtime;

public static class Runtime29Cases
{
    public static int NoRegistration(int x)
    {
        GC.CancelFullGCNotification();
        return x ^ (int)GC.WaitForFullGCApproach() ^ ((int)GC.WaitForFullGCComplete() << 8);
    }

    public static int RegisterAndCancel(int x)
    {
        GC.RegisterForFullGCNotification(99, 98);
        try
        {
            int before = (int)GC.WaitForFullGCApproach(0);
            int after = (int)GC.WaitForFullGCComplete(TimeSpan.FromTicks(9999));
            return x ^ before ^ (after << 8);
        }
        finally
        {
            GC.CancelFullGCNotification();
        }
    }

    public static int CancelTwice(int x)
    {
        GC.RegisterForFullGCNotification(1, 1);
        GC.CancelFullGCNotification();
        GC.CancelFullGCNotification();
        int a = (int)GC.WaitForFullGCApproach(TimeSpan.FromTicks(-19999));
        int b = (int)GC.WaitForFullGCComplete(int.MaxValue);
        return x + a + 100 * b;
    }

    public static int Thresholds(int x)
    {
        int flags = 0;
        try { GC.RegisterForFullGCNotification(x > 0 ? 100 : 0, 1); }
        catch (ArgumentOutOfRangeException) { flags |= 1; }
        try { GC.RegisterForFullGCNotification(99, x > 0 ? int.MaxValue : -1); }
        catch (ArgumentOutOfRangeException) { flags |= 2; }
        return flags ^ (int)GC.WaitForFullGCApproach(0) << 8;
    }

    public static int TimeoutBounds(int x)
    {
        int flags = 0;
        try { GC.WaitForFullGCComplete(-2); }
        catch (ArgumentOutOfRangeException) { flags |= 1; }
        try { GC.WaitForFullGCApproach(TimeSpan.FromTicks(21474836480000L)); }
        catch (ArgumentOutOfRangeException) { flags |= 2; }
        try { GC.WaitForFullGCComplete(TimeSpan.FromTicks(-20000)); }
        catch (ArgumentOutOfRangeException) { flags |= 4; }
        return flags ^ x;
    }

    public static int Settings(int x)
    {
        int modes = (int)GCSettings.LargeObjectHeapCompactionMode;
        if (GCSettings.IsServerGC) modes |= 16;
        return x ^ modes ^ (int)GCSettings.LatencyMode << 8;
    }

    public static int PauseDuration(int x)
    {
        long start = GC.GetTotalPauseDuration().Ticks;
        GC.Collect();
        long end = GC.GetTotalPauseDuration().Ticks;
        return start >= 0 && end >= start ? x ^ 31 : 0;
    }
}
