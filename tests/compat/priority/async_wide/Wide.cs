using System;
using System.Threading;
using System.Threading.Tasks;

public static class Wide
{
    static int completed;
    static TaskCompletionSource<long> signal;
    static TaskCompletionSource<long> gate;
    static ValueTask<long> stored;
    static ValueTask<double> saved;
    static long Word(int x) => ((long)(x ^ 0x56AC12D3) << 32) | (uint)(17 * x + 3);

    static ValueTask<long> IntValue(long x) => new ValueTask<long>(x);
    static ValueTask<double> RealValue(double x) => new ValueTask<double>(x);
    static ValueTask<long> FromLong(Task<long> x) => new ValueTask<long>(x);
    static ValueTask<double> FromDouble(Task<double> x) => new ValueTask<double>(x);

    public static int Original(int x)
    {
        var value = new ValueTask<int>(x);
        return value.AsTask().GetAwaiter().GetResult() == x ? value.Result : -126;
    }

    public static int Zero(int x)
    {
        var i = IntValue(0);
        var d = RealValue(0.0);
        var negative = RealValue(-0.0);
        var flag = new ValueTask<bool>(x > 0);
        if (flag.GetAwaiter().GetResult() != (x > 0)) return -127;
        if (i.AsTask() != i.AsTask() || d.AsTask() != d.AsTask()) return -128;
        if (negative.AsTask() == d.AsTask()) return -129;
        return x + 127;
    }

    public static int Inline(int x)
    {
        long n = Word(x);
        var v = IntValue(n);
        if (!v.IsCompletedSuccessfully || v.GetAwaiter().GetResult() != n || v.Result != n) return -101;
        if (v.AsTask().GetAwaiter().GetResult() != n) return -102;
        var w = new ValueTask<long>(~n);
        if (w.ConfigureAwait(false).GetAwaiter().GetResult() != ~n) return -103;
        return x + 101;
    }

    public static int Real(int x)
    {
        double n = x * 65536.125 - 0.75;
        var v = RealValue(n);
        if (!v.IsCompletedSuccessfully || v.Result != n || v.GetAwaiter().GetResult() != n) return -104;
        if (v.AsTask().Result != n) return -105;
        var z = new ValueTask<double>(-0.0);
        if (1.0 / z.Result != double.NegativeInfinity) return -106;
        return x + 103;
    }

    static async ValueTask<long> Map(ValueTask<long> input)
    {
        try
        {
            long value = await input;
            GC.Collect();
            return value ^ 0x7531913500000000L;
        }
        finally { completed++; }
    }

    static async Task<double> Half(ValueTask<double> input)
    {
        try
        {
            double value = await input.ConfigureAwait(false);
            GC.Collect();
            return value * 0.5;
        }
        finally { completed++; }
    }

    public static int Completion(int x)
    {
        completed = 0;
        var src = new TaskCompletionSource<long>();
        var input = FromLong(src.Task);
        var output = Map(input);
        long expected = Word(x);
        if (output.IsCompleted || input.GetAwaiter().IsCompleted) return -107;
        GC.Collect();
        src.SetResult(expected);
        if (completed != 1 || !output.IsCompletedSuccessfully || input.Result != expected) return -108;
        long actual = output.GetAwaiter().GetResult();
        if (actual != (expected ^ 0x7531913500000000L)) return -109;
        if (output.Result != actual || output.AsTask().GetAwaiter().GetResult() != actual) return -110;
        var direct = Map(IntValue(expected));
        if (!direct.IsCompletedSuccessfully || direct.Result != actual || completed != 2) return -111;
        return x + 107;
    }

    public static int Transfer(int x)
    {
        completed = 0;
        var origin = new TaskCompletionSource<double>();
        var src = new TaskCompletionSource<double>();
        var work = Half(FromDouble(src.Task));
        if (work.IsCompleted) return -112;
        double n = x * 4294967296.0 + 8.5;
        origin.SetResult(n);
        src.SetFromTask(origin.Task);
        GC.Collect();
        if (completed != 1 || !work.IsCompletedSuccessfully) return -113;
        if (work.GetAwaiter().GetResult() != n * 0.5 || FromDouble(work).Result != n * 0.5) return -114;
        return x + 109;
    }

    public static int Fault(int x)
    {
        completed = 0;
        var src = new TaskCompletionSource<long>();
        var error = new InvalidOperationException("wide");
        var output = Map(FromLong(src.Task));
        src.SetException(error);
        if (completed != 1 || !output.IsFaulted || output.IsCanceled) return -115;
        try { return output.Result == 0 ? -116 : -117; }
        catch (InvalidOperationException ex) { if (ex != error) return -118; }
        GC.Collect();
        try { return output.GetAwaiter().GetResult() == 0 ? -119 : -120; }
        catch (InvalidOperationException ex) { return ex == error ? x + ex.Message.Length : -121; }
    }

    public static int Cancel(int x)
    {
        completed = 0;
        var src = new TaskCompletionSource<double>();
        var output = FromDouble(Half(FromDouble(src.Task)));
        src.SetCanceled(new CancellationToken(true));
        if (completed != 1 || !output.IsCanceled || output.IsFaulted) return -122;
        try { return output.GetAwaiter().GetResult() == 0.0 ? -123 : -124; }
        catch (OperationCanceledException ex)
        {
            return ex.CancellationToken.IsCancellationRequested ? x + 113 : -125;
        }
    }

    public static int Block(int x)
    {
        var src = new TaskCompletionSource<long>();
        return FromLong(src.Task).Result == x ? 1 : 0;
    }

    static async ValueTask<long> Combine(ValueTask<long> left, ValueTask<long> right)
    {
        try
        {
            long first = await left;
            double marker = first > 0 ? -76543210987.125 : 918273645.5;
            long second = await right;
            GC.Collect();
            return marker == -76543210987.125 ? first ^ second : 0L;
        }
        finally { completed++; }
    }

    public static int Start(int x)
    {
        if (x == 0)
        {
            completed = 0;
            signal = new TaskCompletionSource<long>();
            gate = new TaskCompletionSource<long>();
            stored = Combine(FromLong(signal.Task), FromLong(gate.Task));
            saved = RealValue(-76543210987.125);
        }
        return !stored.IsCompleted && completed == 0 ? x : -130;
    }

    public static int First(int x)
    {
        if (x == 0) signal.SetResult(0x7123456789ABCDEFL);
        return !stored.IsCompleted && completed == 0 ? x + 129 : -131;
    }

    public static int Finish(int x)
    {
        GC.Collect();
        if (x == 0) gate.SetResult(0x7531913500000000L);
        return stored.IsCompletedSuccessfully && completed == 1 ? x + 131 : -132;
    }

    public static int Recall(int x)
    {
        GC.Collect();
        if (saved.GetAwaiter().GetResult() != -76543210987.125) return -133;
        if (stored.Result != (0x7123456789ABCDEFL ^ 0x7531913500000000L)) return -134;
        return x + 137;
    }
}
