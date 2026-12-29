using System;
using System.Runtime.CompilerServices;
using System.Threading;
using System.Threading.Tasks;

public static class Reads
{
    static int finished;

    static int State(ValueTask<bool> value)
    {
        return (value.IsCompleted ? 1 : 0) + (value.IsCompletedSuccessfully ? 2 : 0) +
               (value.IsCanceled ? 4 : 0) + (value.IsFaulted ? 8 : 0) +
               (value.GetAwaiter().IsCompleted ? 16 : 0);
    }

    public static int Inline(int x)
    {
        ValueTask<bool> empty = default;
        if (State(empty) != 19 || empty.Result || empty.GetAwaiter().GetResult()) return -1;
        var value = new ValueTask<int>(x);
        return value.IsCompletedSuccessfully && value.Result == x ? value.GetAwaiter().GetResult() : -2;
    }

    static async ValueTask<bool> Invert(ValueTask<bool> input)
    {
        try
        {
            bool flag = await input;
            GC.Collect();
            return !flag;
        }
        finally { finished += 1; }
    }

    public static int Queue(int x)
    {
        finished = 0;
        var source = new TaskCompletionSource<bool>();
        var input = new ValueTask<bool>(source.Task);
        var output = Invert(input);
        if (State(input) != 0 || State(output) != 0 || finished != 0) return -3;
        GC.Collect();
        source.SetResult(x > 0);
        GC.Collect();
        if (State(input) != 19 || State(output) != 19 || finished != 1) return -4;
        if (input.Result == output.Result || output.Result != output.GetAwaiter().GetResult()) return -5;
        return x + (output.Result ? 31 : 47);
    }

    public static int Fault(int x)
    {
        var source = new TaskCompletionSource<bool>();
        var error = new InvalidOperationException("same");
        var value = new ValueTask<bool>(source.Task);
        source.SetException(error);
        if (State(value) != 25) return -6;
        try { return value.Result ? -7 : -8; }
        catch (InvalidOperationException ex)
        {
            if (ex != error) return -9;
        }
        GC.Collect();
        try { return value.GetAwaiter().GetResult() ? -10 : -11; }
        catch (InvalidOperationException ex)
        {
            return ex == error ? x + ex.Message.Length : -12;
        }
    }

    public static int Canceled(int x)
    {
        var source = new TaskCompletionSource<bool>();
        var value = new ValueTask<bool>(source.Task);
        source.SetCanceled(new CancellationToken(true));
        if (State(value) != 21) return -13;
        try { return value.Result ? -14 : -15; }
        catch (OperationCanceledException ex)
        {
            if (!ex.CancellationToken.IsCancellationRequested) return -16;
        }
        GC.Collect();
        try { return value.GetAwaiter().GetResult() ? -17 : -18; }
        catch (OperationCanceledException ex)
        {
            return ex.CancellationToken.IsCancellationRequested ? x + 97 : -19;
        }
    }

    public static int Block(int x)
    {
        var source = new TaskCompletionSource<bool>();
        var value = new ValueTask<bool>(source.Task);
        return x + (value.Result ? 1 : 2);
    }

    [AsyncMethodBuilder(typeof(PoolingAsyncValueTaskMethodBuilder<>))]
    static async ValueTask<int> Forward(Task<int> task) => await task;

    public static int Pool(int x)
    {
        var source = new TaskCompletionSource<int>();
        var value = Forward(source.Task);
        if (value.GetAwaiter().IsCompleted || value.IsCompletedSuccessfully) return -20;
        source.SetResult(x);
        GC.Collect();
        if (!value.IsCompletedSuccessfully || value.IsCanceled || value.IsFaulted) return -21;
        return value.GetAwaiter().GetResult();
    }
}
