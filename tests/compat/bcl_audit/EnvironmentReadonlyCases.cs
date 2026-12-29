using System;

public static class EnvironmentReadonlyCases
{
    public static int TickCountMonotonic(int x)
    {
        long before = Environment.TickCount64;
        int low1 = Environment.TickCount;
        int low2 = Environment.TickCount;
        long after = Environment.TickCount64;
        if (after < before) return -1;
        if ((uint)(low1 - (int)before) > (uint)(after - before)) return -2;
        if ((uint)(low2 - low1) > (uint)(after - before)) return -3;
        return 100 + x;
    }

    public static int TickCount64Monotonic(int x)
    {
        long t0 = Environment.TickCount64;
        long t1 = Environment.TickCount64;
        long t2 = Environment.TickCount64;
        long t3 = Environment.TickCount64;
        if (t0 < 0L || t1 < t0 || t2 < t1 || t3 < t2) return -1;
        return 200 + x;
    }

    public static int ProcessorCountExact(int x)
    {
        int p1 = Environment.ProcessorCount;
        int p2 = Environment.ProcessorCount;
        if (p1 <= 0 || p1 != p2 || p1 > 1024) return -1;
        return p1 + x;
    }

    public static int ProcessIdStable(int x)
    {
        int a = Environment.ProcessId;
        int b = Environment.ProcessId;
        int c = Environment.ProcessId;
        if (a <= 0 || a != b || b != c) return -1;
        return 300 + x;
    }

    public static int SystemPageSizeExact(int x)
    {
        int s1 = Environment.SystemPageSize;
        int s2 = Environment.SystemPageSize;
        if (s1 <= 0 || (s1 & (s1 - 1)) != 0 || s1 != s2) return -1;
        return s1 + x;
    }

    public static int Is64BitFlags(int x)
    {
        bool proc64 = Environment.Is64BitProcess;
        bool os64 = Environment.Is64BitOperatingSystem;
        if (proc64 != (IntPtr.Size == 8)) return -1;
        if (proc64 && !os64) return -2;
        return ((proc64 ? 2 : 0) | (os64 ? 1 : 0)) + x;
    }

    public static int NewLineExactAndInterned(int x)
    {
        string a = Environment.NewLine;
        string b = Environment.NewLine;
        if (a == null || a.Length != 2) return -1;
        if (a[0] != '\r' || a[1] != '\n') return -2;
        if (a != "\r\n") return -3;
        if (!object.ReferenceEquals(a, b)) return -4;
        for (int i = 0; i < 32; i++)
        {
            int[] junk = new int[16];
            junk[0] = i;
        }
        GC.Collect(0);
        GC.Collect(1);
        GC.Collect(2);
        if (!object.ReferenceEquals(a, Environment.NewLine)) return -5;
        return 400 + a.Length + x;
    }

    public static int HasShutdownStartedFalse(int x)
    {
        bool h1 = Environment.HasShutdownStarted;
        bool h2 = Environment.HasShutdownStarted;
        if (h1 || h2) return -1;
        return 500 + x;
    }

    public static int CurrentManagedThreadIdStable(int x)
    {
        int t1 = Environment.CurrentManagedThreadId;
        int t2 = Environment.CurrentManagedThreadId;
        int t3 = Environment.CurrentManagedThreadId;
        if (t1 <= 0 || t1 != t2 || t2 != t3) return -1;
        return 600 + x;
    }

    public static int CombinedConsistency(int x)
    {
        int pc = Environment.ProcessorCount;
        int pid = Environment.ProcessId;
        int page = Environment.SystemPageSize;
        long t64 = Environment.TickCount64;
        int t32 = Environment.TickCount;
        int tid = Environment.CurrentManagedThreadId;
        if (pc <= 0 || pid <= 0 || page < 4096 || t64 < 0L || tid <= 0) return -1;
        if (Environment.HasShutdownStarted || !Environment.Is64BitProcess || !Environment.Is64BitOperatingSystem) return -2;
        if (Environment.NewLine != "\r\n") return -3;
        long t64After = Environment.TickCount64;
        if (t64After < t64 || (uint)(t32 - (int)t64) > (uint)(t64After - t64)) return -4;
        return pc + page + 700 + x;
    }

    // Helper for in-process C ABI verification of exact Win32 ProcessId.
    public static int RawProcessId(int x)
    {
        return Environment.ProcessId + x;
    }
}
