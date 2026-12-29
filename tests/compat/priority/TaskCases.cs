using System;
using System.Threading.Tasks;

public static class TaskCases
{
    public static int Completed(int x)
    {
        Task t = Task.CompletedTask;
        t.Wait();
        var a = t.GetAwaiter();
        a.GetResult();
        return (a.IsCompleted && t.IsCompletedSuccessfully && !t.IsFaulted && !t.IsCanceled &&
                t.Exception == null && t.Status == TaskStatus.RanToCompletion ? x : ~x);
    }

    public static int Result(int x)
    {
        var t = Task.FromResult(x);
        var a = t.GetAwaiter();
        return t.IsCompleted && a.IsCompleted && t.Wait(0) && t.Result == x ? a.GetResult() : ~x;
    }

    public static int ValueResult(int x)
    {
        var v = new ValueTask<int>(x);
        var a = v.GetAwaiter();
        return v.IsCompleted && v.IsCompletedSuccessfully && !v.IsFaulted && !v.IsCanceled &&
               a.IsCompleted && v.Result == x ? a.GetResult() : ~x;
    }

    public static int Race(int x)
    {
        var a = Task.FromResult(x);
        var b = Task.FromException<int>(new InvalidOperationException());
        var winner = Task.WhenAny(a, b);
        var other = Task.WhenAny(b, a);
        return winner.Result == a && other.Result == b && other.IsCompletedSuccessfully
            ? winner.GetAwaiter().GetResult().Result : ~x;
    }

    public static int Fault(int x)
    {
        var error = new InvalidOperationException();
        var failed = Task.FromException<int>(error);
        if (failed.Status != TaskStatus.Faulted || !failed.IsCompleted || !failed.IsFaulted ||
            failed.IsCompletedSuccessfully || failed.IsCanceled || failed.Exception.InnerException != error) return ~x;
        try { return failed.GetAwaiter().GetResult(); }
        catch (InvalidOperationException seen) { return seen == error ? x : ~x; }
    }

    public static int JoinArray(int x)
    {
        var tasks = new Task<int>[3];
        tasks[0] = Task.FromResult(x);
        tasks[1] = Task.FromResult(~x);
        tasks[2] = tasks[0];
        var all = Task.WhenAll<int>(tasks);
        tasks[0] = null;
        GC.Collect();
        var values = all.GetAwaiter().GetResult();
        if (all.Result != values || tasks.Length != values.Length) return 0;
        return unchecked(values[0] * 31 + values[1] + values[2]);
    }

    public static int JoinAwaiter(int x)
    {
        var tasks = new Task<int>[1];
        tasks[0] = Task.FromResult(x);
        var awaiter = Task.WhenAll<int>(tasks).GetAwaiter();
        GC.Collect();
        return awaiter.GetResult()[0];
    }

    public static int JoinError(int x)
    {
        var first = new InvalidOperationException();
        var second = new TaskSchedulerException();
        var tasks = new Task<int>[3];
        tasks[0] = Task.FromResult(x);
        tasks[1] = Task.FromException<int>(first);
        tasks[2] = Task.FromException<int>(second);
        var all = Task.WhenAll<int>(tasks);
        if (!all.IsFaulted || all.Exception.InnerException != first) return 0;
        try { return all.GetAwaiter().GetResult()[0]; }
        catch (InvalidOperationException seen) { return first == seen ? x ^ 13 : 0; }
    }

    public static int JoinEmpty(int x)
    {
        var tasks = new Task<int>[x & 1];
        try { return Task.WhenAll<int>(tasks).Result.Length + x; }
        catch (ArgumentException) { return x ^ 47; }
    }

    public static int Blocking(int x)
    {
        var error = new TaskSchedulerException();
        try
        {
            if (x < 0) return Task.FromException<int>(error).Result;
            Task.FromException(error).Wait();
            return 0;
        }
        catch (AggregateException ex) { return ex.InnerException == error ? x ^ 31 : ~x; }
    }

    public static int Timeout(int x)
    {
        try { return Task.FromResult(x).Wait(x) ? x : ~x; }
        catch (ArgumentOutOfRangeException) { return x ^ 57; }
    }

    public static int NullError(int x)
    {
        try { return Task.FromException<int>(null).Result; }
        catch (ArgumentNullException) { return x ^ 67; }
    }
}
