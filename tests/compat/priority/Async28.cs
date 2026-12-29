using System;
using System.Threading;
using System.Threading.Tasks;

public static class Async28Cases
{
    public static int Race(int x)
    {
        var a = new TaskCompletionSource<int>();
        var b = new TaskCompletionSource<int>();
        var race = Task.WhenAny(a.Task, b.Task);
        var proxy = race.Unwrap();
        if (proxy.IsCompleted) return -1;
        GC.Collect();
        b.SetResult(x);
        a.SetResult(~x);
        return proxy != b.Task && race.Result == b.Task ? proxy.Result ^ 3 : -2;
    }

    public static int RaceFault(int x)
    {
        var a = new TaskCompletionSource();
        var b = new TaskCompletionSource();
        var proxy = Task.WhenAny(a.Task, b.Task).Unwrap();
        var error = new InvalidOperationException();
        a.SetException(new Exception[] {error, new ArgumentException()});
        b.SetResult();
        GC.Collect();
        try { proxy.GetAwaiter().GetResult(); }
        catch (InvalidOperationException e)
        {
            return e == error && proxy.Exception.InnerExceptions.Count == 2 ? x ^ 5 : -3;
        }
        return -4;
    }

    public static int RaceCancel(int x)
    {
        var a = new TaskCompletionSource<int>();
        var b = new TaskCompletionSource<int>();
        var token = new CancellationToken(true);
        var proxy = Task.WhenAny(a.Task, b.Task).Unwrap();
        a.SetCanceled(token);
        b.SetResult(x);
        try { _ = proxy.GetAwaiter().GetResult(); }
        catch (TaskCanceledException e) { return e.CancellationToken == token && proxy.IsCanceled ? x ^ 7 : -5; }
        return -6;
    }

    public static int WaitCancel(int x)
    {
        var c = new CancellationTokenSource();
        var a = new TaskCompletionSource<int>((object)x);
        var proxy = a.Task.WaitAsync(c.Token);
        if (proxy == a.Task || proxy.IsCompleted) return -7;
        c.Cancel();
        a.SetResult(31);
        GC.Collect();
        try { _ = proxy.GetAwaiter().GetResult(); }
        catch (OperationCanceledException e)
        {
            return e.CancellationToken == c.Token && proxy.IsCanceled ?
                (int)a.Task.AsyncState ^ a.Task.Result : -8;
        }
        return -9;
    }

    public static int WaitFirst(int x)
    {
        var c = new CancellationTokenSource();
        var a = new TaskCompletionSource<int>();
        var first = a.Task.WaitAsync(c.Token);
        var second = a.Task.WaitAsync(TimeSpan.FromTicks(-10000), c.Token);
        GC.Collect();
        a.SetResult(x);
        c.Cancel();
        return first != second && first.IsCompletedSuccessfully && second.Result == x ? first.Result ^ 11 : -10;
    }

    public static int WaitFault(int x)
    {
        var c = new CancellationTokenSource();
        var a = new TaskCompletionSource();
        var proxy = a.Task.WaitAsync(c.Token);
        var fault = new ArgumentException();
        a.SetException(fault);
        c.Cancel();
        try { proxy.GetAwaiter().GetResult(); }
        catch (ArgumentException e) { return e == fault && proxy.Exception.InnerException == e ? x ^ 13 : -11; }
        return -12;
    }

    public static int DelayCancel(int x)
    {
        var c = new CancellationTokenSource();
        var linked = CancellationTokenSource.CreateLinkedTokenSource(c.Token);
        var delay = Task.Delay(-1, linked.Token);
        if (delay.IsCompleted) return -13;
        c.Cancel();
        try { delay.GetAwaiter().GetResult(); }
        catch (TaskCanceledException e)
        {
            return e.Task == delay && e.CancellationToken == linked.Token && delay.IsCanceled ? x ^ 17 : -14;
        }
        return -15;
    }

    public static int Siblings(int x)
    {
        var c = new CancellationTokenSource();
        var a = new TaskCompletionSource<int>();
        var b = new TaskCompletionSource<int>();
        var first = a.Task.WaitAsync(c.Token);
        var second = b.Task.WaitAsync(c.Token);
        var delay = Task.Delay(TimeSpan.FromTicks(-10000), c.Token);
        a.SetResult(x);
        c.Cancel();
        b.SetResult(~x);
        return second.IsCanceled && delay.IsCanceled && b.Task.IsCompletedSuccessfully ? first.Result ^ 19 : -16;
    }

    public static int WaitJoin(int x)
    {
        var source = new CancellationTokenSource();
        var a = new TaskCompletionSource<int>();
        var b = new TaskCompletionSource<int>();
        var combined = Task.WhenAll(a.Task, b.Task).WaitAsync(source.Token);
        a.SetResult(x);
        b.SetResult(23);
        GC.Collect();
        source.Cancel();
        int[] result = combined.GetAwaiter().GetResult();
        return result[0] ^ result[1];
    }

    public static int Chain(int x)
    {
        var c = new CancellationTokenSource();
        var a = new TaskCompletionSource<int>();
        var b = new TaskCompletionSource<int>();
        var task = Task.WhenAny(a.Task, b.Task).WaitAsync(c.Token).Unwrap().WaitAsync(c.Token);
        GC.Collect();
        b.SetResult(x);
        c.Cancel();
        return task.Result ^ 29;
    }

    public static int CancelLinksFirst(int x)
    {
        var c = new CancellationTokenSource();
        var d = CancellationTokenSource.CreateLinkedTokenSource(c.Token);
        var a = new TaskCompletionSource<int>();
        var t1 = a.Task.WaitAsync(c.Token);
        var t2 = a.Task.WaitAsync(d.Token);
        var winner = Task.WhenAny(t1, t2);
        c.Cancel();
        a.SetResult(x);
        return (winner.Result == t2 ? x ^ 1 : x ^ 2);
    }

    public static int CancelLinksLast(int x)
    {
        var c = new CancellationTokenSource();
        var a = new TaskCompletionSource<int>();
        var t1 = a.Task.WaitAsync(c.Token);
        var d = CancellationTokenSource.CreateLinkedTokenSource(c.Token);
        var t2 = a.Task.WaitAsync(d.Token);
        var winner = Task.WhenAny(t1, t2);
        c.Cancel();
        a.SetResult(x);
        return (winner.Result == t2 ? x ^ 1 : x ^ 2);
    }

    public static int CancelReset(int x)
    {
        var c = new CancellationTokenSource();
        var a = new TaskCompletionSource<int>();
        var t1 = a.Task.WaitAsync(c.Token);
        if (!c.TryReset()) return -1;
        var t2 = a.Task.WaitAsync(c.Token);
        c.Cancel();
        a.SetResult(x);
        return (t1.IsCanceled ? x ^ 1 : x ^ 2) + (t2.IsCanceled ? 8 : 16);
    }

    public static int CancelResetLink(int x)
    {
        var c = new CancellationTokenSource();
        var d = CancellationTokenSource.CreateLinkedTokenSource(c.Token);
        if (!c.TryReset()) return -1;
        c.Cancel();
        return d.IsCancellationRequested ? x ^ 1 : x ^ 2;
    }

    public static int CancelResetDelay(int x)
    {
        var c = new CancellationTokenSource();
        var t1 = Task.Delay(-1, c.Token);
        if (!c.TryReset()) return -1;
        var t2 = Task.Delay(-1, c.Token);
        c.Cancel();
        return (t1.IsCanceled ? x ^ 1 : x ^ 2) + (t2.IsCanceled ? 8 : 16);
    }
}
