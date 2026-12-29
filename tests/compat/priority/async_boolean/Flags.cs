using System;
using System.Threading.Tasks;

public static class Flags
{
    static TaskCompletionSource<int> source;
    static TaskCompletionSource<int> gate;
    static TaskCompletionSource<int> tail;
    static Task<bool> first;
    static ValueTask<bool> second;
    static Task<int> final;
    static int phase;

    static async Task<bool> Test()
    {
        try
        {
            int value = await source.Task;
            return value > 0;
        }
        finally { phase += 10; }
    }

    static async ValueTask<bool> Match()
    {
        var saved = first;
        try
        {
            int mode = await gate.Task;
            GC.Collect();
            bool value;
            if (mode == 1) value = await saved;
            else value = await saved.ConfigureAwait(false);
            bool other = await saved;
            if (value != other || value != saved.Result) throw new InvalidOperationException("task mismatch");
            return value;
        }
        finally { phase += 100; }
    }

    static async Task<int> Consume()
    {
        var saved = second.Preserve();
        try
        {
            int mode = await tail.Task;
            GC.Collect();
            bool value;
            if (mode == 1) value = await saved;
            else value = await saved.ConfigureAwait(false);
            bool other = await saved;
            GC.Collect();
            if (value != other || value != saved.Result) throw new InvalidOperationException("value mismatch");
            return (value ? 100 : 200) + mode;
        }
        finally { phase += 1000; }
    }

    static void Start(int value)
    {
        phase = 1;
        source = new TaskCompletionSource<int>();
        gate = new TaskCompletionSource<int>();
        tail = new TaskCompletionSource<int>();
        if (value != 0)
        {
            source.SetResult(value);
            gate.SetResult(1);
            tail.SetResult(1);
        }
        first = Test();
        second = Match().Preserve();
        final = Consume();
    }

    static int Snapshot()
    {
        return phase * 100 + (first.IsCompleted ? 1 : 0) + (second.IsCompleted ? 2 : 0) +
               (final.IsCompleted ? 4 : 0) + (second.AsTask() == first ? 8 : 0);
    }

    public static int ReadyYes(int x)
    {
        if (x == 0) Start(1);
        return x + Snapshot();
    }

    public static int ReadyNo(int x)
    {
        if (x == 0) Start(-1);
        return x + Snapshot();
    }

    public static int Begin(int x)
    {
        if (x == 0) Start(0);
        return x + Snapshot();
    }

    public static int Open(int x)
    {
        if (x == 0) gate.SetResult(1);
        return x + Snapshot();
    }

    public static int Configure(int x)
    {
        if (x == 0) gate.SetResult(2);
        return x + Snapshot();
    }

    public static int Tail(int x)
    {
        if (x == 0) tail.SetResult(1);
        return x + Snapshot();
    }

    public static int TailConfigured(int x)
    {
        if (x == 0) tail.SetResult(2);
        return x + Snapshot();
    }

    public static int Yes(int x)
    {
        if (x == 0) source.SetResult(3);
        return x + Snapshot();
    }

    public static int No(int x)
    {
        if (x == 0) source.SetResult(0);
        return x + Snapshot();
    }

    public static int Fail(int x)
    {
        if (x == 0) source.SetException(new InvalidOperationException("flag"));
        return x + Snapshot();
    }

    public static int Cancel(int x)
    {
        if (x == 0) source.SetCanceled();
        return x + Snapshot();
    }

    public static int Poll(int x)
    {
        GC.Collect();
        return x + Snapshot();
    }

    public static int Read(int x)
    {
        if (!final.IsCompleted) return -1;
        try
        {
            int result = final.GetAwaiter().GetResult();
            if (first.Result != second.Result || second.Result != second.AsTask().Result) return -2;
            return result + x;
        }
        catch (OperationCanceledException)
        {
            return x + (first.IsCanceled && second.IsCanceled && final.IsCanceled ? 501 : -501);
        }
        catch (InvalidOperationException ex)
        {
            return x + (first.IsFaulted && second.IsFaulted && final.IsFaulted ? 600 : -600) + ex.Message.Length;
        }
    }

    public static int Block(int x) => x + (second.GetAwaiter().GetResult() ? 1 : 0);
}
