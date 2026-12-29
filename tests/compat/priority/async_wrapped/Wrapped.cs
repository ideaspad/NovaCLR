using System;
using System.Threading;
using System.Threading.Tasks;

public static class Wrapped
{
    static TaskCompletionSource<bool> source;
    static TaskCompletionSource<int> gate;
    static ValueTask<bool> saved;
    static Task<bool> copy;
    static ValueTask<bool> relay;
    static Task<bool> reader;
    static int phase;

    static ValueTask<bool> Wrap(Task<bool> input) => new ValueTask<bool>(input);
    static ValueTask<int> WrapInt(Task<int> input) => new ValueTask<int>(input);

    public static int Integer(int x)
    {
        var src = new TaskCompletionSource<int>();
        src.SetResult(x);
        return WrapInt(src.Task).GetAwaiter().GetResult();
    }

    static async ValueTask<bool> Bridge(ValueTask<bool> input)
    {
        try
        {
            bool flag = await input;
            phase += 1;
            int n = await gate.Task;
            GC.Collect();
            return n == 4 && flag;
        }
        finally { phase += 10; }
    }

    static async Task<bool> Consume(Task<bool> input)
    {
        try
        {
            ValueTask<bool> value = new ValueTask<bool>(input);
            bool flag = await value.ConfigureAwait(false);
            GC.Collect();
            return !flag;
        }
        finally { phase += 100; }
    }

    static int State()
    {
        int bits = (saved.IsCompleted ? 1 : 0) + (saved.IsCompletedSuccessfully ? 2 : 0) +
                   (saved.IsCanceled ? 4 : 0) + (saved.IsFaulted ? 8 : 0) +
                   (relay.IsCompleted ? 16 : 0) + (reader.IsCompleted ? 32 : 0);
        return phase * 100 + bits;
    }

    public static int Begin(int x)
    {
        if (x == 0)
        {
            phase = 0;
            source = new TaskCompletionSource<bool>();
            gate = new TaskCompletionSource<int>();
            saved = Wrap(source.Task).Preserve();
            copy = saved.AsTask();
            relay = Bridge(saved).Preserve();
            reader = Consume(relay.AsTask());
        }
        return x + State();
    }

    public static int Signal(int x)
    {
        if (x == 0) source.SetResult(true);
        return x + State();
    }

    public static int No(int x)
    {
        if (x == 0) source.SetResult(false);
        return x + State();
    }

    public static int Release(int x)
    {
        if (x == 0) gate.SetResult(4);
        return x + State();
    }

    public static int Fail(int x)
    {
        if (x == 0) source.SetException(new InvalidOperationException("wrapper"));
        return x + State();
    }

    public static int Cancel(int x)
    {
        if (x == 0) source.SetCanceled(new CancellationToken(true));
        return x + State();
    }

    public static int Poll(int x)
    {
        GC.Collect();
        if (saved.AsTask() != source.Task || copy != saved.AsTask() ||
            saved.GetAwaiter().IsCompleted != copy.IsCompleted ||
            relay.IsCompletedSuccessfully != reader.IsCompletedSuccessfully ||
            relay.IsCanceled != reader.IsCanceled || relay.IsFaulted != reader.IsFaulted) return -21;
        return x + State();
    }

    static int Inspect(int index)
    {
        try
        {
            bool result;
            if (index == 0) result = saved.GetAwaiter().GetResult();
            else if (index == 1) result = saved.Result;
            else if (index == 2) result = relay.GetAwaiter().GetResult();
            else if (index == 3) result = relay.AsTask().GetAwaiter().GetResult();
            else result = !reader.GetAwaiter().GetResult();
            return result ? 101 : 202;
        }
        catch (OperationCanceledException ex)
        {
            return ex.CancellationToken.IsCancellationRequested ? 501 : 502;
        }
        catch (InvalidOperationException ex) { return 600 + ex.Message.Length; }
    }

    public static int Read(int x)
    {
        if (!reader.IsCompleted || !relay.IsCompleted) return -22;
        int outcome = Inspect(0);
        for (int n = 1; n <= 4; ++n)
        {
            GC.Collect();
            if (Inspect(n) != outcome) return -23;
        }
        return x + outcome;
    }

    public static int Null(int x)
    {
        try { return Wrap(null).IsCompleted ? -31 : -32; }
        catch (ArgumentNullException ex) { return x + ex.ParamName.Length; }
    }

    public static int Local(int x)
    {
        var pending = new TaskCompletionSource<bool>();
        var wrapper = new ValueTask<bool>(pending.Task);
        if (wrapper.IsCompleted || wrapper.GetAwaiter().IsCompleted) return -41;
        pending.SetResult(x > 0);
        if (!wrapper.IsCompletedSuccessfully || wrapper.AsTask() != pending.Task) return -42;
        return x + (wrapper.GetAwaiter().GetResult() ? 3 : 4);
    }

    public static int Block(int x) => x + (saved.GetAwaiter().GetResult() ? 1 : 0);
}
