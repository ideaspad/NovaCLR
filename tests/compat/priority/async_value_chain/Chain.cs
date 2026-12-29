using System;
using System.Threading.Tasks;

public static class Chain
{
    static TaskCompletionSource<int> source;
    static TaskCompletionSource<int> gate;
    static TaskCompletionSource<int> cleanup;
    static ValueTask<int> output;
    static int state;

    static async ValueTask<int> Direct()
    {
        int x = await new ValueTask<int>(19);
        int y = await new ValueTask<int>(-7).ConfigureAwait(false);
        state += 10;
        return x + y;
    }

    static async ValueTask<int> Produce()
    {
        try
        {
            int x = await source.Task;
            return x + 100;
        }
        finally
        {
            GC.Collect();
            state += 10;
        }
    }

    static async ValueTask<int> Consume()
    {
        var saved = Produce().Preserve();
        try
        {
            int scale = await gate.Task;
            state += 100;
            GC.Collect();
            int a = await saved;
            int b = await saved.ConfigureAwait(false);
            GC.Collect();
            if (!saved.IsCompletedSuccessfully || a != b || saved.Result != a)
                throw new InvalidOperationException("bad capture");
            return scale * a + b;
        }
        finally
        {
            state += 1000;
            int n = await cleanup.Task;
            GC.Collect();
            state += n * 10000;
        }
    }

    static void Reset()
    {
        state = 1;
        source = new TaskCompletionSource<int>();
        gate = new TaskCompletionSource<int>();
        cleanup = new TaskCompletionSource<int>();
    }

    static int Snapshot()
    {
        return state + (output.IsCompleted ? 1 : 0) + (output.IsCompletedSuccessfully ? 2 : 0)
               + (output.IsFaulted ? 3 : 0) + (output.IsCanceled ? 4 : 0);
    }

    public static int Inline(int x)
    {
        if (x == 0)
        {
            Reset();
            output = Direct().Preserve();
        }
        return x + Snapshot();
    }

    public static int Ready(int x)
    {
        if (x == 0)
        {
            Reset();
            source.SetResult(17);
            gate.SetResult(3);
            cleanup.SetResult(2);
            output = Consume().Preserve();
        }
        return x + Snapshot();
    }

    public static int Begin(int x)
    {
        if (x == 0)
        {
            Reset();
            output = Consume().Preserve();
        }
        return x + Snapshot();
    }

    public static int Warm(int x)
    {
        if (x == 0)
        {
            Reset();
            source.SetResult(-103);
            output = Consume().Preserve();
        }
        return x + Snapshot();
    }

    public static int Open(int x)
    {
        if (x == 0) gate.SetResult(3);
        return x + Snapshot();
    }

    public static int Supply(int x)
    {
        if (x == 0) source.SetResult(17);
        return x + Snapshot();
    }

    public static int Fail(int x)
    {
        if (x == 0) source.SetException(new InvalidOperationException("input"));
        return x + Snapshot();
    }

    public static int Cancel(int x)
    {
        if (x == 0) source.SetCanceled();
        return x + Snapshot();
    }

    public static int Finish(int x)
    {
        if (x == 0) cleanup.SetResult(2);
        return x + Snapshot();
    }

    public static int Replace(int x)
    {
        if (x == 0) cleanup.SetException(new DivideByZeroException("closer"));
        return x + Snapshot();
    }

    public static int Abort(int x)
    {
        if (x == 0) cleanup.SetCanceled();
        return x + Snapshot();
    }

    public static int Poll(int x)
    {
        GC.Collect();
        return x + Snapshot();
    }

    static int ReadOne(int route)
    {
        try
        {
            if (route == 0) return output.GetAwaiter().GetResult();
            if (route == 1) return output.Result;
            return output.AsTask().GetAwaiter().GetResult();
        }
        catch (OperationCanceledException) { return output.IsCanceled ? 501 : -501; }
        catch (InvalidOperationException ex) { return (output.IsFaulted ? 600 : -600) + ex.Message.Length; }
        catch (DivideByZeroException ex) { return (output.IsFaulted ? 700 : -700) + ex.Message.Length; }
    }

    public static int Read(int x)
    {
        if (!output.IsCompleted) return -1;
        int result = ReadOne(0);
        GC.Collect();
        if (result != ReadOne(1) || result != ReadOne(2)) return -2;
        return result + x;
    }

    public static int Block(int x) => output.GetAwaiter().GetResult() + x;
}
