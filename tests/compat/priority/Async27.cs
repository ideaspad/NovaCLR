using System;
using System.Threading;
using System.Threading.Tasks;

public static class Async27Cases
{
    public static int Identity(int x)
    {
        var a = new TaskCompletionSource<int>();
        var b = new TaskCompletionSource<int>();
        int id = a.Task.Id;
        if (id == 0 || b.Task.Id == id) return -1;
        a.SetResult(x);
        var t = new ValueTask<int>(a.Task).AsTask();
        GC.Collect();
        return t.Id == id && t.Id == a.Task.Id ? t.Result ^ 17 : -2;
    }

    public static int Unwrap(int x)
    {
        var pending = new TaskCompletionSource<int>();
        var winner = Task.FromResult(x);
        var outer = Task.WhenAny(pending.Task, winner);
        GC.Collect();
        var result = outer.Unwrap();
        pending.SetResult(~x);
        return result == winner ? result.Result ^ 19 : -3;
    }

    public static int UnwrapFault(int x)
    {
        var error = new InvalidOperationException();
        Task first = Task.FromException(error);
        Task second = Task.CompletedTask;
        var winner = Task.WhenAny(first, second).Unwrap();
        try { winner.GetAwaiter().GetResult(); }
        catch (InvalidOperationException e) { return e == error && winner == first ? x ^ 23 : -4; }
        return -5;
    }

    public static int UnwrapNull(int x)
    {
        try
        {
            if (x < 0) _ = TaskExtensions.Unwrap((Task<Task>)null);
            else _ = TaskExtensions.Unwrap((Task<Task<int>>)null);
        }
        catch (ArgumentNullException e) { return x ^ e.ParamName.Length; }
        return -6;
    }

    public static int Linked(int x)
    {
        var source = new CancellationTokenSource();
        var token = source.Token;
        var linked = CancellationTokenSource.CreateLinkedTokenSource(token);
        source.CancelAfter(-1);
        source.CancelAfter(TimeSpan.FromTicks(-10000));
        if (source.IsCancellationRequested || linked.IsCancellationRequested) return -7;
        source.CancelAsync().GetAwaiter().GetResult();
        if (!source.CancelAsync().IsCompletedSuccessfully || !linked.IsCancellationRequested) return -8;
        source.CancelAfter(7);
        linked.CancelAfter(TimeSpan.FromTicks(10000));
        try { token.ThrowIfCancellationRequested(); }
        catch (OperationCanceledException e) { return token == e.CancellationToken ? x ^ 29 : -9; }
        return -10;
    }

    public static int Disposed(int x)
    {
        var source = new CancellationTokenSource();
        source.Dispose();
        var failure = source.CancelAsync();
        if (!failure.IsFaulted) return -11;
        try { failure.GetAwaiter().GetResult(); }
        catch (ObjectDisposedException) { return x ^ 31; }
        return -12;
    }

    public static int Invalid(int x)
    {
        var source = new CancellationTokenSource();
        source.Dispose();
        try
        {
            if (x < 0) source.CancelAfter(-2);
            else source.CancelAfter(TimeSpan.FromTicks(-20000));
        }
        catch (ArgumentOutOfRangeException e) { return x ^ e.ParamName.Length; }
        return -13;
    }

    public static int CancelDisposed(int x)
    {
        var source = new CancellationTokenSource();
        source.Dispose();
        try { source.CancelAfter(-1); }
        catch (ObjectDisposedException) { return x ^ 37; }
        return -14;
    }

    public static int Transfer(int x)
    {
        var source = new TaskCompletionSource<int>((object)x);
        var copy = new TaskCompletionSource<int>((object)~x);
        var first = new InvalidOperationException();
        var errors = new Exception[] {first, new ArgumentException()};
        source.SetException(errors);
        copy.SetFromTask(source.Task);
        errors[0] = null;
        GC.Collect();
        if (copy.Task.Exception.InnerExceptions.Count != 2 || copy.Task.Id == source.Task.Id) return -15;
        try { _ = copy.Task.GetAwaiter().GetResult(); }
        catch (InvalidOperationException e) { return e == first ? (int)copy.Task.AsyncState : -16; }
        return -17;
    }
}
