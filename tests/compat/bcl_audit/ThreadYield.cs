using System;
using System.Threading;

public static class Entry
{
    public static int YieldValue(int x) => Thread.Yield() ? 1 : 0;

    public static int YieldOnly(int x)
    {
        Thread.Yield();
        return x;
    }

    public static int SleepZero(int x)
    {
        Thread.Sleep(0);
        return x;
    }

    public static int Mixed(int x)
    {
        int id = Environment.CurrentManagedThreadId;
        Thread.Yield();
        Thread.Sleep(x - x);
        GC.Collect();
        Thread.Yield();
        return id == Environment.CurrentManagedThreadId ? x : ~x;
    }

    public static int Negative(int x)
    {
        try { Thread.Sleep(x < -1 ? x : -2); }
        catch (ArgumentOutOfRangeException) { return x; }
        return ~x;
    }

    public static int Duration(int x)
    {
        Thread.Sleep(new TimeSpan(x % 10000));
        return x;
    }

    public static int DurationRange(int x)
    {
        try { Thread.Sleep(new TimeSpan(x < 0 ? -20000L : 21474836480000L)); }
        catch (ArgumentOutOfRangeException) { return x; }
        return ~x;
    }

    // Only invoked on NovaCLR, which rejects blocking waits.
    public static int Blocked(int x)
    {
        Thread.Sleep(x < 0 ? -1 : 1);
        return x;
    }

    public static int BlockedDuration(int x)
    {
        Thread.Sleep(new TimeSpan(x < 0 ? -10000L : 10000L));
        return x;
    }

    public static void Main()
    {
        int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (Func<int, int> test in new Func<int, int>[] { YieldOnly, SleepZero, Mixed, Negative, Duration, DurationRange })
        {
            int[] results = Array.ConvertAll(values, value => test(value));
            Console.WriteLine("Entry\t" + test.Method.Name + "\t" + string.Join("\t", results));
        }
    }
}
