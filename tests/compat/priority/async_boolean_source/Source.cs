using System;
using System.Threading;
using System.Threading.Tasks;

public static class Source
{
    static TaskCompletionSource<bool> origin;
    static TaskCompletionSource<bool> relay;
    static TaskCompletionSource<int> gate;
    static Task<bool> first;
    static ValueTask<bool> second;
    static int phase;

    static async Task<bool> Primary(TaskCompletionSource<bool> input)
    {
        try
        {
            bool result = await input.Task;
            phase += 1;
            int n = await gate.Task;
            GC.Collect();
            return n == 3 && input.Task.Result == result ? result : !result;
        }
        finally { phase += 100; }
    }

    static async ValueTask<bool> Secondary(Task<bool> input)
    {
        try
        {
            bool result = await input.ConfigureAwait(true);
            phase += 10;
            int n = await gate.Task;
            GC.Collect();
            return n == 3 && input.Result == result ? result : !result;
        }
        finally { phase += 1000; }
    }

    static int State()
    {
        return phase * 100 + (origin.Task.IsCompleted ? 1 : 0) + (relay.Task.IsCompleted ? 2 : 0) +
               (first.IsCompleted ? 4 : 0) + (second.IsCompleted ? 8 : 0) + (gate.Task.IsCompleted ? 16 : 0);
    }

    static void Launch(bool queued)
    {
        phase = 0;
        origin = queued ? new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously) :
                          new TaskCompletionSource<bool>();
        relay = new TaskCompletionSource<bool>();
        gate = queued ? new TaskCompletionSource<int>(TaskCreationOptions.RunContinuationsAsynchronously) :
                        new TaskCompletionSource<int>();
        first = Primary(origin);
        second = Secondary(origin.Task).Preserve();
    }

    public static int Begin(int x)
    {
        if (x == 0) Launch(false);
        return x + State();
    }

    public static int Queued(int x)
    {
        if (x == 0) Launch(true);
        return x + State();
    }

    public static int Yes(int x)
    {
        if (x == 0) origin.SetResult(true);
        return x + State();
    }

    public static int TryYes(int x)
    {
        bool changed = origin.TrySetResult(true);
        return x + State() + (changed ? 32 : 0);
    }

    public static int No(int x)
    {
        if (x == 0 && !origin.TrySetResult(false)) return -11;
        return x + State();
    }

    public static int Cancel(int x)
    {
        if (x == 0) origin.SetCanceled(new CancellationToken(true));
        return x + State();
    }

    public static int TryCancel(int x)
    {
        if (x == 0 && !origin.TrySetCanceled()) return -12;
        return x + State();
    }

    public static int Fail(int x)
    {
        if (x == 0) origin.SetException(new InvalidOperationException("first"));
        return x + State();
    }

    public static int Multiple(int x)
    {
        if (x == 0)
        {
            var errors = new Exception[] { new DivideByZeroException("other"), new InvalidOperationException("last") };
            if (!origin.TrySetException(errors)) return -13;
            errors[0] = null;
        }
        return x + State();
    }

    public static int Transfer(int x)
    {
        if (x == 0) relay.SetFromTask(origin.Task);
        if (relay.TrySetFromTask(origin.Task)) return -14;
        return x + State();
    }

    public static int TryTransfer(int x)
    {
        if (relay.TrySetFromTask(origin.Task) != (x == 0)) return -24;
        return x + State();
    }

    public static int Late(int x)
    {
        if (x == 0)
        {
            Task<bool> retained = origin.Task;
            GC.Collect();
            if (retained != origin.Task || retained == relay.Task) return -25;
            first = Primary(origin);
            second = Secondary(retained).Preserve();
        }
        return x + State();
    }

    public static int Early(int x)
    {
        try { relay.TrySetFromTask(origin.Task); return -15; }
        catch (ArgumentException) { return x + State(); }
    }

    public static int Repeat(int x)
    {
        if (origin.TrySetResult(true) || origin.TrySetCanceled() ||
            origin.TrySetException(new ArithmeticException("late"))) return -16;
        try { origin.TrySetException((Exception)null); return -26; }
        catch (ArgumentNullException) { }
        try { origin.TrySetException(new Exception[] { null }); return -27; }
        catch (ArgumentException) { }
        try { origin.SetResult(false); return -17; }
        catch (InvalidOperationException) { return x + State(); }
    }

    public static int Release(int x)
    {
        if (x == 0) gate.SetResult(3);
        return x + State();
    }

    public static int Poll(int x)
    {
        GC.Collect();
        return x + State();
    }

    static int ReadOne(int slot)
    {
        try
        {
            bool result;
            if (slot == 0) result = origin.Task.GetAwaiter().GetResult();
            else if (slot == 1) result = relay.Task.GetAwaiter().GetResult();
            else if (slot == 2) result = first.GetAwaiter().GetResult();
            else result = second.GetAwaiter().GetResult();
            return result ? 101 : 202;
        }
        catch (OperationCanceledException ex)
        {
            return ex.CancellationToken.IsCancellationRequested ? 501 : 502;
        }
        catch (InvalidOperationException ex) { return 600 + ex.Message.Length; }
        catch (DivideByZeroException ex) { return 700 + ex.Message.Length; }
    }

    public static int Read(int x)
    {
        if (!first.IsCompleted || !second.IsCompleted || !relay.Task.IsCompleted) return -21;
        int result = ReadOne(0);
        GC.Collect();
        if (ReadOne(1) != result || ReadOne(2) != result || ReadOne(3) != result) return -22;
        if (first.IsCanceled != origin.Task.IsCanceled || second.IsFaulted != relay.Task.IsFaulted) return -23;
        int errors = origin.Task.IsFaulted ? origin.Task.Exception.InnerExceptions.Count * 10 +
                                              relay.Task.Exception.InnerExceptions.Count : 0;
        return x + result + errors * 10000;
    }

    public static int Block(int x) => x + (origin.Task.GetAwaiter().GetResult() ? 1 : 0);
}
