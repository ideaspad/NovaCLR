using System;
using System.Threading;
using System.Threading.Tasks;

public static class Async25Cases
{
    public static int Plain(int x)
    {
        var source = new TaskCompletionSource();
        var awaiter = source.Task.ConfigureAwait(x > 0).GetAwaiter();
        if (awaiter.IsCompleted) return 1;
        source.SetResult();
        awaiter.GetResult();
        return awaiter.IsCompleted ? x ^ 2 : 3;
    }

    public static int PlainFailure(int x)
    {
        var error = new InvalidOperationException();
        var awaiter = Task.FromException(error).ConfigureAwait(false).GetAwaiter();
        if (!awaiter.IsCompleted) return 4;
        try { awaiter.GetResult(); }
        catch (InvalidOperationException e) { return e == error ? x ^ 5 : 6; }
        return 7;
    }

    public static int Immediate(int x)
    {
        var first = ValueTask.CompletedTask.ConfigureAwait(false);
        var second = new ValueTask<int>(x).ConfigureAwait(true);
        GC.Collect();
        var a = first.GetAwaiter();
        var b = second.GetAwaiter();
        GC.Collect();
        a.GetResult();
        return a.IsCompleted && b.IsCompleted ? b.GetResult() : 8;
    }

    public static int Shared(int x)
    {
        var source = new TaskCompletionSource<int>();
        var a = new ValueTask(source.Task).ConfigureAwait(true).GetAwaiter();
        var b = new ValueTask<int>(source.Task).ConfigureAwait(false).GetAwaiter();
        if (a.IsCompleted || b.IsCompleted) return 9;
        GC.Collect();
        source.SetResult(~x);
        a.GetResult();
        return a.IsCompleted && b.IsCompleted ? b.GetResult() : 10;
    }

    public static int Fault(int x)
    {
        var error = new InvalidOperationException();
        var value = ValueTask.FromException<int>(error).ConfigureAwait(false);
        var other = ValueTask.FromException(error).ConfigureAwait(true);
        try { other.GetAwaiter().GetResult(); }
        catch (InvalidOperationException e) { if (e == error) x ^= 11; }
        try { return value.GetAwaiter().GetResult(); }
        catch (InvalidOperationException e) { return e == error ? x ^ 12 : 13; }
    }

    public static int Canceled(int x)
    {
        var token = new CancellationToken(true);
        var a = ValueTask.FromCanceled(token).ConfigureAwait(false).GetAwaiter();
        var b = ValueTask.FromCanceled<int>(token).ConfigureAwait(true).GetAwaiter();
        try { a.GetResult(); }
        catch (TaskCanceledException e) { if (e.CancellationToken == token) x ^= 14; }
        try { return b.GetResult(); }
        catch (TaskCanceledException e) { return e.CancellationToken == token ? x ^ 15 : 16; }
    }

    public static int Suppress(int x)
    {
        var fault = Task.FromException(new ArgumentException());
        var a = fault.ConfigureAwait(ConfigureAwaitOptions.SuppressThrowing).GetAwaiter();
        var b = Task.FromCanceled(new CancellationToken(true)).ConfigureAwait(
            ConfigureAwaitOptions.SuppressThrowing | ConfigureAwaitOptions.ForceYielding).GetAwaiter();
        a.GetResult();
        b.GetResult();
        return a.IsCompleted && !b.IsCompleted && fault.IsFaulted ? x ^ 17 : 18;
    }

    public static int Yield(int x)
    {
        var a = Task.CompletedTask.ConfigureAwait(ConfigureAwaitOptions.ForceYielding).GetAwaiter();
        var b = Task.FromResult(x).ConfigureAwait(
            ConfigureAwaitOptions.ContinueOnCapturedContext | ConfigureAwaitOptions.ForceYielding).GetAwaiter();
        if (a.IsCompleted || b.IsCompleted) return 19;
        a.GetResult();
        return b.GetResult();
    }

    public static int OptionsInvalid(int x)
    {
        try { _ = Task.CompletedTask.ConfigureAwait((ConfigureAwaitOptions)8); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "options") x ^= 20; }
        try { _ = Task.FromResult(x).ConfigureAwait(ConfigureAwaitOptions.SuppressThrowing); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "options") x ^= 21; }
        return x;
    }
}
