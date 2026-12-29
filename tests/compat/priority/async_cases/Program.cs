using System;
using System.Globalization;
using System.Threading.Tasks;

// Call the very same delegate bodies directly and through Task APIs. Only
// the managed reference writer executes the unsupported scheduling paths.
public sealed class AsyncReceiver
{
    public int Total;
    public int Apply(int value) => Total = unchecked(Total * 17 + value);
    public int Cancel(int value) => throw new TaskCanceledException("stop");
    public int Resume(Task<int> parent) => Apply(parent.GetAwaiter().GetResult());
}

public static class AsyncCallbacks
{
    public delegate int Handler(int value);

    extension(int value)
    {
        private int Step() => unchecked(value * 3 + 7);
    }

    public static int Direct(int x)
    {
        var receiver = new AsyncReceiver();
        Handler apply = receiver.Apply;
        apply(x.Step());
        return apply(x);
    }

    public static int Conditional(int x)
    {
        AsyncReceiver receiver = x < 0 ? null : new AsyncReceiver();
        receiver?.Total = x.Step();
        return receiver == null ? ~x : receiver.Apply(x);
    }

    public static int StopChain(int x)
    {
        var receiver = new AsyncReceiver();
        Handler first = receiver.Apply;
        Handler stop = receiver.Cancel;
        Handler chain = first + stop + first;
        try { return chain(x.Step()); }
        catch (OperationCanceledException ex) { return receiver.Total ^ ex.HResult; }
    }

    public static int WrappedCancel(int x)
    {
        try
        {
            var cause = new TaskCanceledException(x < 0 ? "early" : "late");
            throw new TaskSchedulerException("dispatch", cause);
        }
        catch (TaskSchedulerException ex)
        {
            var root = ex.GetBaseException();
            return (root == ex.InnerException ? root.Message.Length : -1) ^ ex.HResult ^ root.HResult;
        }
    }

    public static int Finally(int x)
    {
        var receiver = new AsyncReceiver();
        try
        {
            if (x < 0) throw new TaskCanceledException();
            receiver.Apply(x);
        }
        catch (OperationCanceledException ex) { receiver.Apply(ex.HResult); }
        finally { receiver.Apply(x.Step()); }
        return receiver.Total;
    }

    public static int Recovery(int x)
    {
        var receiver = new AsyncReceiver();
        Handler apply = receiver.Apply;
        Handler stop = receiver.Cancel;
        Handler remaining = apply + stop - stop;
        return remaining(x.Step());
    }
}

public static class AsyncThrows
{
    public static int Uncaught(int x)
    {
        if (x < 0) throw new TaskCanceledException("canceled");
        throw new TaskSchedulerException("schedule");
    }
}

public static class AsyncPending
{
    public static int Completed(int x) => Task.CompletedTask.IsCompleted ? x : ~x;
    public static int ResultProperty(int x) => Task.FromResult(x).Result;
    public static int Faulted(int x) => Task.FromException<int>(new TaskSchedulerException()).IsFaulted ? x : ~x;
    public static int FromResult(int x) => Task.FromResult(x).GetAwaiter().GetResult();
    public static int ValueResult(int x) => new ValueTask<int>(x).GetAwaiter().GetResult();

    public static int Join(int x)
    {
        var a = Task.FromResult(x);
        var b = Task.FromResult(~x);
        var all = Task.WhenAll(a, b, a).GetAwaiter().GetResult();
        return unchecked(all[0] * 31 + all[1] + all[2]);
    }

    public static int Race(int x)
    {
        var a = Task.FromResult(x);
        var b = Task.FromResult(~x);
        return Task.WhenAny(b, a).GetAwaiter().GetResult().GetAwaiter().GetResult();
    }

    public static int Continue(int x)
    {
        var receiver = new AsyncReceiver();
        return Task.FromResult(x).ContinueWith(receiver.Resume,
            TaskContinuationOptions.ExecuteSynchronously).GetAwaiter().GetResult();
    }

    private static async Task<int> Wait(Task<int> input)
    {
        try { return unchecked((await input.ConfigureAwait(false)) + 19); }
        catch (OperationCanceledException) { return -9; }
        catch (TaskSchedulerException) { return -11; }
    }

    public static int Suspend(int x)
    {
        var source = new TaskCompletionSource<int>();
        var output = Wait(source.Task);
        if (output.IsCompleted) throw new InvalidOperationException("expected suspension");
        if (x < 0) source.SetCanceled();
        else if (x == 0) source.SetException(new TaskSchedulerException());
        else source.SetResult(x);
        return output.GetAwaiter().GetResult();
    }
}

static class Program
{
    static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Func<int, int>[] methods = [
            AsyncCallbacks.Direct, AsyncCallbacks.Conditional, AsyncCallbacks.StopChain,
            AsyncCallbacks.WrappedCancel, AsyncCallbacks.Finally, AsyncThrows.Uncaught,
            AsyncPending.Completed, AsyncPending.ResultProperty, AsyncPending.Faulted, AsyncPending.FromResult,
            AsyncPending.ValueResult, AsyncPending.Join, AsyncPending.Race, AsyncPending.Continue,
            AsyncPending.Suspend, AsyncCallbacks.Recovery
        ];
        foreach (var invoke in methods)
        {
            int Observe(int value)
            {
                if (invoke.Method.DeclaringType != typeof(AsyncThrows)) return invoke(value);
                try { invoke(value); }
                catch (TaskCanceledException ex) when (value < 0) { return ex.HResult; }
                catch (TaskSchedulerException ex) when (value >= 0) { return ex.HResult; }
                throw new InvalidOperationException("missing exception");
            }
            var values = Array.ConvertAll(inputs, Observe);
            Console.WriteLine($"{invoke.Method.MetadataToken:X8}\t{invoke.Method.DeclaringType.Name}\t{invoke.Method.Name}\t{string.Join("\t", values)}");
        }
    }
}
