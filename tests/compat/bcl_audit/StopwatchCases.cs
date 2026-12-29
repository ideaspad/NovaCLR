using System;
using System.Diagnostics;

public static class StopwatchCases
{
    private static Stopwatch s_saved;
    private static long s_savedTicks;

    private sealed class Holder
    {
        public Stopwatch Sw;
        public object Erased;
    }

    public static int ReadFrequency(int x)
    {
        long f1 = Stopwatch.Frequency;
        long f2 = Stopwatch.Frequency;
        if (f1 <= 0 || f1 != f2) return -1;
        return (int)(f1 / 1000L) + x;
    }

    public static int ReadHighResolution(int x)
    {
        bool h1 = Stopwatch.IsHighResolution;
        bool h2 = Stopwatch.IsHighResolution;
        if (h1 != h2) return -1;
        return (h1 ? 10 : 0) + x;
    }

    public static int TimestampMonotonic(int x)
    {
        long t0 = Stopwatch.GetTimestamp();
        long t1 = Stopwatch.GetTimestamp();
        long t2 = Stopwatch.GetTimestamp();
        long t3 = Stopwatch.GetTimestamp();
        if (t0 <= 0 || t1 < t0 || t2 < t1 || t3 < t2) return -1;
        return 100 + x;
    }

    public static int ElapsedTimeTwoArgExact(int x)
    {
        long freq = Stopwatch.Frequency;
        TimeSpan zero = Stopwatch.GetElapsedTime(123456L, 123456L);
        if (zero.Ticks != 0L) return -1;
        TimeSpan oneSec = Stopwatch.GetElapsedTime(0L, freq);
        if (oneSec.Ticks != TimeSpan.TicksPerSecond) return -2;
        TimeSpan negOneSec = Stopwatch.GetElapsedTime(freq, 0L);
        if (negOneSec.Ticks != -TimeSpan.TicksPerSecond) return -3;
        long factor = (long)(x & 3);
        TimeSpan scaled = Stopwatch.GetElapsedTime(500L, 500L + freq * factor);
        if (scaled.Ticks != TimeSpan.TicksPerSecond * factor) return -4;
        TimeSpan negTwo = Stopwatch.GetElapsedTime(1000L, 1000L - freq * 2L);
        if (negTwo.Ticks != -2L * TimeSpan.TicksPerSecond) return -5;
        long halfFreq = freq / 2L;
        TimeSpan half = Stopwatch.GetElapsedTime(10L, 10L + halfFreq);
        if (half.Ticks != (long)((double)halfFreq * (10000000.0 / (double)freq))) return -6;
        return (int)(oneSec.Ticks / 10000L) + (int)(scaled.Ticks / 100000L) + x;
    }

    public static int ElapsedTimeOneArg(int x)
    {
        long start = Stopwatch.GetTimestamp();
        TimeSpan now = Stopwatch.GetElapsedTime(start);
        if (now.Ticks < 0L) return -1;
        TimeSpan shifted = Stopwatch.GetElapsedTime(start - Stopwatch.Frequency);
        if (shifted.Ticks < TimeSpan.TicksPerSecond) return -2;
        return 200 + x;
    }

    public static int NewStopwatchDefaults(int x)
    {
        Stopwatch sw = new Stopwatch();
        if (sw == null) return -1;
        if (sw.IsRunning) return -2;
        if (sw.ElapsedTicks != 0L) return -3;
        if (sw.ElapsedMilliseconds != 0L) return -4;
        if (sw.Elapsed.Ticks != 0L) return -5;
        sw.Stop();
        if (sw.IsRunning || sw.ElapsedTicks != 0L) return -6;
        sw.Reset();
        if (sw.IsRunning || sw.ElapsedTicks != 0L) return -7;
        return 300 + x;
    }

    public static int StartStopFreezeIdempotent(int x)
    {
        Stopwatch sw = new Stopwatch();
        sw.Start();
        if (!sw.IsRunning) return -1;
        long runningTicks = sw.ElapsedTicks;
        if (runningTicks < 0L) return -2;
        // Second Start while running is idempotent.
        sw.Start();
        if (!sw.IsRunning) return -3;
        sw.Stop();
        if (sw.IsRunning) return -4;
        long t1 = sw.ElapsedTicks;
        long m1 = sw.ElapsedMilliseconds;
        long e1 = sw.Elapsed.Ticks;
        if (t1 < 0L || m1 < 0L || e1 < 0L) return -5;
        if (m1 != e1 / 10000L) return -6;
        // Second Stop while stopped is idempotent and preserves frozen elapsed ticks.
        sw.Stop();
        if (sw.IsRunning) return -7;
        if (sw.ElapsedTicks != t1) return -8;
        if (sw.ElapsedMilliseconds != m1) return -9;
        if (sw.Elapsed.Ticks != e1) return -10;
        return 400 + x;
    }

    public static int StartNewResetRestart(int x)
    {
        Stopwatch sw = Stopwatch.StartNew();
        if (sw == null || !sw.IsRunning) return -1;
        if (sw.ElapsedTicks < 0L) return -2;
        sw.Stop();
        if (sw.IsRunning) return -3;
        long frozen = sw.ElapsedTicks;
        if (frozen < 0L) return -4;
        sw.Reset();
        if (sw.IsRunning) return -5;
        if (sw.ElapsedTicks != 0L || sw.ElapsedMilliseconds != 0L || sw.Elapsed.Ticks != 0L) return -6;
        sw.Restart();
        if (!sw.IsRunning) return -7;
        if (sw.ElapsedTicks < 0L) return -8;
        sw.Stop();
        if (sw.IsRunning || sw.ElapsedTicks < 0L) return -9;
        return 500 + x;
    }

    public static int MultipleIndependentInstances(int x)
    {
        Stopwatch a = Stopwatch.StartNew();
        Stopwatch b = new Stopwatch();
        Stopwatch c = Stopwatch.StartNew();
        a.Stop();
        long aTicks = a.ElapsedTicks;
        c.Reset();
        if (a.IsRunning || b.IsRunning || c.IsRunning) return -1;
        if (b.ElapsedTicks != 0L || c.ElapsedTicks != 0L) return -2;
        b.Start();
        if (!b.IsRunning || a.IsRunning || a.ElapsedTicks != aTicks) return -3;
        b.Stop();
        if (object.ReferenceEquals(a, b) || !object.ReferenceEquals(a, a)) return -4;
        if (a == b || a != a) return -5;
        if (!a.Equals(a) || a.Equals(b)) return -6;
        return 600 + x;
    }

    public static int NullReceiverExceptions(int x)
    {
        Stopwatch n = null;
        int caught = 0;
        try { n.Start(); } catch (NullReferenceException) { caught++; }
        try { n.Stop(); } catch (NullReferenceException) { caught++; }
        try { n.Reset(); } catch (NullReferenceException) { caught++; }
        try { n.Restart(); } catch (NullReferenceException) { caught++; }
        try { if (n.IsRunning) caught += 100; } catch (NullReferenceException) { caught++; }
        try { if (n.ElapsedTicks >= 0) caught += 100; } catch (NullReferenceException) { caught++; }
        try { if (n.ElapsedMilliseconds >= 0) caught += 100; } catch (NullReferenceException) { caught++; }
        try { if (n.Elapsed.Ticks >= 0) caught += 100; } catch (NullReferenceException) { caught++; }
        if (caught != 8) return -caught;
        Stopwatch ok = Stopwatch.StartNew();
        ok.Stop();
        if (ok.IsRunning || ok.ElapsedTicks < 0L) return -99;
        return 700 + caught + x;
    }

    public static int ObjectCastAndArrayRoundTrip(int x)
    {
        Stopwatch sw = Stopwatch.StartNew();
        sw.Stop();
        long ticks = sw.ElapsedTicks;
        object o = sw;
        if (!(o is Stopwatch)) return -1;
        if (o is string) return -2;
        Stopwatch back = (Stopwatch)o;
        if (!object.ReferenceEquals(sw, back) || back.ElapsedTicks != ticks) return -3;
        int badCast = 0;
        try { string s = (string)o; if (s != null) badCast = -10; }
        catch (InvalidCastException) { badCast = 1; }
        if (badCast != 1) return -4;
        object[] arr = new object[2];
        arr[0] = sw;
        arr[1] = null;
        Stopwatch fromArr = (Stopwatch)arr[0];
        if (!object.ReferenceEquals(sw, fromArr) || arr[1] != null) return -5;
        if (fromArr.ElapsedTicks != ticks) return -6;
        return 800 + x;
    }

    private static Stopwatch MakeStarted()
    {
        return Stopwatch.StartNew();
    }

    private static long StopAndRead(Stopwatch sw)
    {
        sw.Stop();
        return sw.ElapsedTicks;
    }

    public static int HelperAndGcRootPreservation(int x)
    {
        Stopwatch local = MakeStarted();
        long localTicks = StopAndRead(local);
        Holder box = new Holder();
        box.Sw = Stopwatch.StartNew();
        box.Sw.Stop();
        long boxTicks = box.Sw.ElapsedTicks;
        box.Erased = box.Sw;
        s_saved = Stopwatch.StartNew();
        s_saved.Stop();
        s_savedTicks = s_saved.ElapsedTicks;

        // Allocate garbage and force full GC to verify Stopwatch root liveness.
        for (int i = 0; i < 64; i++)
        {
            Stopwatch temp = Stopwatch.StartNew();
            temp.Stop();
            int[] junk = new int[32];
            junk[0] = i;
        }
        GC.Collect(0);
        GC.Collect(1);
        GC.Collect(2);

        if (local.IsRunning || local.ElapsedTicks != localTicks) return -1;
        if (box.Sw.IsRunning || box.Sw.ElapsedTicks != boxTicks) return -2;
        if (!object.ReferenceEquals(box.Sw, box.Erased)) return -3;
        if (s_saved == null || s_saved.IsRunning || s_saved.ElapsedTicks != s_savedTicks) return -4;
        return 900 + x;
    }

    public static int ReadSavedAcrossInvocations(int x)
    {
        if (s_saved == null) return 0;
        if (s_saved.IsRunning || s_saved.ElapsedTicks != s_savedTicks) return -1;
        return 1000 + x;
    }
}
