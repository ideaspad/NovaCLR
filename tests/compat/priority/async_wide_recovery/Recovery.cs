using System;
using System.Threading;
using System.Threading.Tasks;

public static class Recovery
{
    static int events;
    static int measured;
    static TaskCompletionSource<long> second;
    static TaskCompletionSource<long> first;
    static TaskCompletionSource<double> backup;
    static TaskCompletionSource<double> cleanup;
    static ValueTask<long> pending;
    static ValueTask<double> saved;

    const long Key = 0x7123456789ABCDEFL;
    const double Marker = -76543210987.125;

    static long Word(int x) => Key ^ ((long)x << 32) ^ (uint)x;

    // The compiler captures the parameters in order of use.
    static async ValueTask<long> Recover(ValueTask<double> alternate, ValueTask<long> input)
    {
        events = 1;
        try
        {
            long value = await input;
            events = 12;
            return value ^ Key;
        }
        catch (InvalidOperationException ex)
        {
            events = 13;
            double value = await alternate;
            GC.Collect();
            events = 134;
            if (value > 0) throw;
            return value == Marker ? Key + ex.Message.Length : 0;
        }
        finally
        {
            events = events * 10 + 5;
            double stamp = await new ValueTask<double>(cleanup.Task);
            GC.Collect();
            events = events * 10 + (stamp == Marker ? 6 : 0);
        }
    }

    public static int Mixed(int x)
    {
        first = new TaskCompletionSource<long>();
        backup = new TaskCompletionSource<double>();
        cleanup = new TaskCompletionSource<double>();
        var error = new InvalidOperationException("broken");
        var later = new ArithmeticException("later");
        var work = Recover(new ValueTask<double>(backup.Task), new ValueTask<long>(first.Task));
        if (work.IsCompleted || events != 1) return -101;
        GC.Collect();
        if (x == 0) first.SetResult(Key + 7);
        else if (x == int.MinValue) first.SetCanceled(new CancellationToken(true));
        else first.SetException(error);
        if (work.IsCompleted || events != (x == 0 ? 125 : x == int.MinValue ? 15 : 13)) return -102;
        GC.Collect();
        // Rethrow the original failure for both inputs. For MaxValue the
        // awaited cleanup then supersedes it with a different exception.
        backup.SetResult(x == -1 || x == int.MaxValue ? 1.0 : Marker);
        if (work.IsCompleted || events != (x == 0 ? 125 : x == int.MinValue ? 15 : 1345)) return -103;
        GC.Collect();
        if (x == int.MaxValue) cleanup.SetException(later);
        else cleanup.SetResult(Marker);
        GC.Collect();
        if (events != (x == 0 ? 1256 : x == int.MinValue ? 156 : x == int.MaxValue ? 1345 : 13456))
            return -104;
        try
        {
            long value = work.GetAwaiter().GetResult();
            return work.IsCompletedSuccessfully && value == (x == 0 ? (Key + 7) ^ Key : Key + 6) &&
                   (x == 0 || x == 1) ? x + 101 : -105;
        }
        catch (InvalidOperationException ex) { return x == -1 && ex == error && work.IsFaulted ? x + 101 : -106; }
        catch (ArithmeticException ex) { return x == int.MaxValue && ex == later && work.IsFaulted ? x + 101 : -107; }
        catch (OperationCanceledException ex)
        {
            return x == int.MinValue && ex.CancellationToken.IsCancellationRequested && work.IsCanceled
                ? x + 101 : -108;
        }
    }

    static async ValueTask<double> Measure(ValueTask<long> gate, ValueTask<double> input)
    {
        try { return await input; }
        catch (InvalidOperationException ex)
        {
            GC.Collect();
            return Marker + ex.Message.Length;
        }
        finally
        {
            long bits = await gate.ConfigureAwait(false);
            if (bits == Key) measured++;
        }
    }

    public static int MeasureResult(int x)
    {
        measured = 0;
        var signal = new TaskCompletionSource<double>();
        var gate = new TaskCompletionSource<long>();
        var work = Measure(new ValueTask<long>(gate.Task), new ValueTask<double>(signal.Task));
        if (work.IsCompleted || measured != 0) return -109;
        double expected = x == 0 ? -0.0 : x * 4294967296.0 + 0.875;
        if (x < 0)
        {
            signal.SetException(new InvalidOperationException("fault"));
            expected = Marker + 5;
        }
        else signal.SetResult(expected);
        if (work.IsCompleted || measured != 0) return -110;
        GC.Collect();
        gate.SetResult(Key);
        if (!work.IsCompletedSuccessfully || measured != 1 || work.Result != expected) return -111;
        if (x == 0 && 1.0 / work.AsTask().Result != double.NegativeInfinity) return -112;
        return x + 103;
    }

    static async ValueTask<long> WithLong(long mask, ValueTask<double> input)
    {
        try { return await input == Marker ? mask ^ Key : 0; }
        finally { events++; }
    }

    static async ValueTask<double> WithDouble(ValueTask<long> input, double offset)
    {
        try { return await input == Key ? offset : 0.0; }
        finally { events++; }
    }

    public static int LongArgument(int x)
    {
        events = 0;
        var source = new TaskCompletionSource<double>();
        var work = WithLong(Word(x), new ValueTask<double>(source.Task));
        if (work.IsCompleted || events != 0) return -113;
        GC.Collect();
        source.SetResult(Marker);
        return work.Result == (Word(x) ^ Key) && events == 1 ? x + 107 : -114;
    }

    public static int DoubleArgument(int x)
    {
        events = 0;
        var source = new TaskCompletionSource<long>();
        double expected = x == 0 ? -0.0 : x * 32768.0 + 0.125;
        var work = WithDouble(new ValueTask<long>(source.Task), expected);
        if (work.IsCompleted || events != 0) return -115;
        GC.Collect();
        source.SetResult(Key);
        if (x == 0 && 1.0 / work.Result != double.NegativeInfinity) return -116;
        return work.Result == expected && events == 1 ? x + 109 : -117;
    }

    public static int Start(int x)
    {
        if (x == 0)
        {
            first = new TaskCompletionSource<long>();
            backup = new TaskCompletionSource<double>();
            cleanup = new TaskCompletionSource<double>();
            pending = Recover(new ValueTask<double>(backup.Task), new ValueTask<long>(first.Task));
            measured = 0;
            second = new TaskCompletionSource<long>();
            saved = Measure(new ValueTask<long>(second.Task), new ValueTask<double>(Marker));
        }
        return !pending.IsCompleted && !saved.IsCompleted && measured == 0 && events == 1 ? x + 113 : -118;
    }

    public static int Fail(int x)
    {
        if (x == 0)
        {
            first.SetException(new InvalidOperationException("deferred"));
            second.SetResult(Key);
        }
        GC.Collect();
        return !pending.IsCompleted && saved.IsCompletedSuccessfully && measured == 1 && events == 13 ? x + 127 : -119;
    }

    public static int Resume(int x)
    {
        if (x == 0) backup.SetResult(Marker);
        GC.Collect();
        return !pending.IsCompleted && events == 1345 ? x + 131 : -120;
    }

    public static int Finish(int x)
    {
        if (x == 0) cleanup.SetResult(Marker);
        GC.Collect();
        if (!pending.IsCompletedSuccessfully || pending.Result != Key + 8 || events != 13456) return -121;
        return saved.Result == Marker && measured == 1 ? x + 137 : -122;
    }
}
