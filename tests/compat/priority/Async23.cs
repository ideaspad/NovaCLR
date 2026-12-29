using System;
using System.Threading;
using System.Threading.Tasks;

public static class Async23Cases
{
    public static int Transfer(int x)
    {
        var a = new TaskCompletionSource<int>();
        var b = new TaskCompletionSource<int>();
        var pending = Task.WhenAll(a.Task, b.Task);
        a.SetFromTask(Task.FromResult(x));
        if (pending.IsCompleted || a.TrySetFromTask(Task.FromResult(~x))) return 21;
        if (!b.TrySetFromTask(a.Task)) return 22;
        return pending.Result[0] + pending.Result[1];
    }

    public static int Duplicate(int x)
    {
        var source = new TaskCompletionSource<int>();
        source.SetResult(x);
        try { source.SetFromTask(Task.FromResult(~x)); }
        catch (InvalidOperationException) { return source.Task.Result; }
        return 23;
    }

    public static int TransferVoid(int x)
    {
        var source = new TaskCompletionSource();
        var next = Task.WhenAny(source.Task, new TaskCompletionSource().Task);
        source.SetFromTask(Task.FromResult(x));
        if (source.TrySetFromTask(Task.CompletedTask)) return 24;
        return source.Task.IsCompletedSuccessfully && next.Result == source.Task ? x ^ 25 : 26;
    }

    public static int TransferFaults(int x)
    {
        var cause = new InvalidOperationException();
        var all = Task.WhenAll(Task.FromException(cause), Task.FromException(new ArgumentException()));
        var source = new TaskCompletionSource();
        if (!source.TrySetFromTask(all) || !source.Task.IsFaulted) return 27;
        if (source.Task.Exception.InnerException != cause) return 28;
        try { source.Task.GetAwaiter().GetResult(); }
        catch (InvalidOperationException e) { return e == cause ? x ^ 29 : 30; }
        return 31;
    }

    public static int TransferCanceled(int x)
    {
        var source = new TaskCompletionSource<int>();
        var token = new CancellationToken(true);
        source.SetFromTask(Task.FromCanceled<int>(token));
        if (!source.Task.IsCanceled || source.Task.Exception != null) return 32;
        try { return source.Task.GetAwaiter().GetResult(); }
        catch (TaskCanceledException e) { return e.CancellationToken == token ? x ^ 33 : 34; }
    }

    public static int InvalidTransfer(int x)
    {
        var source = new TaskCompletionSource();
        try { source.SetFromTask(null); }
        catch (ArgumentNullException) { x ^= 35; }
        try { source.TrySetFromTask(source.Task); }
        catch (ArgumentException e) { if (e.ParamName == "completedTask") x ^= 36; }
        source.SetFromTask(Task.CompletedTask);
        try { source.TrySetFromTask(new TaskCompletionSource().Task); }
        catch (ArgumentException) { x ^= 37; }
        return x;
    }

    public static int BoxedTask(int x)
    {
        var source = new TaskCompletionSource<int>();
        var v = new ValueTask<int>(source.Task);
        var awaiter = v.GetAwaiter();
        if (v.IsCompleted || awaiter.IsCompleted || v.AsTask() != source.Task) return 38;
        var copy = v.Preserve();
        GC.Collect();
        source.SetResult(x);
        if (!awaiter.IsCompleted || !copy.IsCompletedSuccessfully || copy.Result != x) return 39;
        return awaiter.GetResult() ^ 40;
    }

    public static int ValueFault(int x)
    {
        var error = new InvalidOperationException();
        var v = ValueTask.FromException<int>(error);
        if (!v.IsFaulted || v.AsTask().Exception.InnerException != error) return 41;
        try { return v.Result; }
        catch (InvalidOperationException seen) { return seen == error ? x ^ 42 : 43; }
    }

    public static int CancelValue(int x)
    {
        var token = new CancellationToken(true);
        var v = ValueTask.FromCanceled<int>(token);
        if (!v.IsCanceled || !v.AsTask().IsCanceled) return 44;
        try { return v.GetAwaiter().GetResult(); }
        catch (TaskCanceledException seen) { return seen.CancellationToken == token ? x ^ 45 : 46; }
    }

    public static int ValueInputs(int x)
    {
        try { ValueTask.FromCanceled<int>(CancellationToken.None); }
        catch (ArgumentOutOfRangeException) { x ^= 47; }
        try { ValueTask.FromException<int>(null); }
        catch (ArgumentNullException) { x ^= 48; }
        try { _ = new ValueTask<int>(null); }
        catch (ArgumentNullException) { x ^= 49; }
        return x;
    }

    public static int ValueCompare(int x)
    {
        var v = ValueTask.FromResult(x);
        var other = new ValueTask<int>(x);
        return v == other && v.Equals(v.Preserve()) && v != ValueTask.FromResult(~x)
            ? v.AsTask().Result : 50;
    }

    public static int TaskCompare(int x)
    {
        var a = new TaskCompletionSource<int>();
        var b = new TaskCompletionSource<int>();
        a.SetResult(x);
        b.SetResult(x);
        var v = new ValueTask<int>(a.Task);
        if (v == new ValueTask<int>(b.Task) || v.Equals(ValueTask.FromResult(x))) return 51;
        return v == new ValueTask<int>(a.Task) && v.AsTask() == a.Task ? x ^ 52 : 53;
    }
}

