using System;
using System.Threading;
using System.Threading.Tasks;

public static class Async24Cases
{
    public static int Completed(int x)
    {
        var value = ValueTask.CompletedTask;
        var awaiter = value.GetAwaiter();
        GC.Collect();
        if (!value.IsCompleted || !awaiter.IsCompleted || !value.IsCompletedSuccessfully) return 1;
        awaiter.GetResult();
        return value.AsTask() == Task.CompletedTask ? x ^ 2 : 3;
    }

    public static int DefaultValue(int x)
    {
        ValueTask value = default;
        var wrapped = new ValueTask(Task.CompletedTask);
        if (value == wrapped || !value.Equals(ValueTask.CompletedTask)) return 4;
        return value.Preserve() != value || !value.IsCompletedSuccessfully ? 5 : ~x;
    }

    public static int Deferred(int x)
    {
        var source = new TaskCompletionSource();
        var value = new ValueTask(source.Task);
        var awaiter = value.GetAwaiter();
        var copy = value.Preserve();
        if (value.IsCompleted || awaiter.IsCompleted || copy.AsTask() != source.Task) return 6;
        GC.Collect();
        source.SetResult();
        awaiter.GetResult();
        return copy == value && value.IsCompletedSuccessfully && awaiter.IsCompleted ? x ^ 7 : 8;
    }

    public static int Distinct(int x)
    {
        var first = new TaskCompletionSource();
        var second = new TaskCompletionSource();
        var a = new ValueTask(first.Task);
        var b = new ValueTask(second.Task);
        first.SetResult();
        second.SetResult();
        return a != b && !a.Equals(b) && a.Equals(new ValueTask(first.Task)) ? x ^ 9 : 10;
    }

    public static int Fault(int x)
    {
        var cause = new InvalidOperationException();
        var value = ValueTask.FromException(cause);
        if (!value.IsCompleted || value.IsCompletedSuccessfully || !value.IsFaulted || value.IsCanceled) return 11;
        var copy = value.Preserve();
        if (copy.AsTask().Exception.InnerException != cause) return 12;
        try { copy.GetAwaiter().GetResult(); }
        catch (InvalidOperationException e) { return e == cause ? x ^ 13 : 14; }
        return 15;
    }

    public static int Canceled(int x)
    {
        var token = new CancellationToken(true);
        var value = ValueTask.FromCanceled(token);
        if (!value.IsCanceled || !value.IsCompleted || value.IsFaulted || value.IsCompletedSuccessfully) return 16;
        try { value.GetAwaiter().GetResult(); }
        catch (TaskCanceledException e) { return e.CancellationToken == token ? x ^ 17 : 18; }
        return 19;
    }

    public static int Invalid(int x)
    {
        try { _ = new ValueTask(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "task") x ^= 20; }
        try { _ = ValueTask.FromException(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "exception") x ^= 21; }
        try { _ = ValueTask.FromCanceled(new CancellationToken(false)); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "cancellationToken") x ^= 22; }
        return x;
    }

    public static int Coexist(int x)
    {
        var source = new TaskCompletionSource<int>();
        var a = new ValueTask(source.Task);
        var b = new ValueTask<int>(source.Task);
        var first = a.GetAwaiter();
        var second = b.GetAwaiter();
        GC.Collect();
        source.SetResult(x);
        first.GetResult();
        return a.AsTask() == b.AsTask() && a.IsCompletedSuccessfully ? second.GetResult() : 23;
    }
}
