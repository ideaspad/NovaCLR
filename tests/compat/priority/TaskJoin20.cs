using System;
using System.Threading.Tasks;

public static class TaskJoin20Cases
{
    public static int Snapshot(int x)
    {
        var first = new TaskCompletionSource<int>();
        var second = new TaskCompletionSource<int>();
        var tasks = new[] { first.Task, Task.FromResult(3), second.Task, first.Task };
        var all = Task.WhenAll(tasks);
        tasks[0] = null;
        tasks[2] = Task.FromResult(7);
        if (all.IsCompleted) return 11;
        second.SetResult(~x);
        if (all.IsCompleted) return 13;
        GC.Collect();
        first.SetResult(x);
        var awaiter = all.GetAwaiter();
        GC.Collect();
        var result = awaiter.GetResult();
        return result == all.Result && result.Length == 4 && result[0] == result[3]
            ? unchecked(result[0] * 31 + result[1] + result[2]) : 17;
    }

    public static int Span(int x)
    {
        var source = new TaskCompletionSource<int>();
        var all = Task.WhenAll(source.Task, Task.FromResult(7), source.Task);
        if (all.IsCompleted) return 19;
        source.SetResult(x);
        var result = all.Result;
        return unchecked(result[0] + result[1] * result[2]);
    }

    public static int FaultOrder(int x)
    {
        var a = new TaskCompletionSource<int>();
        var b = new TaskCompletionSource<int>();
        var first = new TaskSchedulerException();
        var second = new InvalidOperationException();
        var joined = Task.WhenAll(a.Task, b.Task);
        b.SetException(second);
        if (joined.IsCompleted) return 23;
        a.SetException(first);
        if (!joined.IsFaulted || joined.Exception.InnerException != first) return 29;
        try { return joined.GetAwaiter().GetResult()[0]; }
        catch (TaskSchedulerException error) { return error == first ? x ^ 37 : 31; }
    }

    public static int FaultBeforeCancel(int x)
    {
        var a = new TaskCompletionSource<int>();
        var b = new TaskCompletionSource<int>();
        var error = new TaskSchedulerException();
        var all = Task.WhenAll(a.Task, b.Task);
        a.SetCanceled();
        if (all.IsCompleted) return 41;
        b.SetException(error);
        return all.IsFaulted && all.Exception.InnerException == error ? x ^ 43 : 47;
    }

    public static int Canceled(int x)
    {
        var source = new TaskCompletionSource<int>();
        var all = Task.WhenAll(source.Task, Task.FromResult(x));
        source.SetCanceled();
        if (!all.IsCanceled || all.Exception != null) return 53;
        try { return all.GetAwaiter().GetResult()[0]; }
        catch (TaskCanceledException) { return x ^ 59; }
    }

    public static int Race(int x)
    {
        var a = new TaskCompletionSource<int>();
        var b = new TaskCompletionSource<int>();
        var race = Task.WhenAny(a.Task, b.Task);
        if (race.IsCompleted) return 61;
        b.SetResult(x);
        if (race.Result != b.Task) return 67;
        a.SetResult(~x);
        return race.GetAwaiter().GetResult().Result;
    }

    public static int Duplicate(int x)
    {
        var source = new TaskCompletionSource<int>();
        var race = Task.WhenAny(source.Task, source.Task);
        if (race.IsCompleted) return 71;
        source.SetResult(x);
        return race.Result == source.Task ? race.Result.Result ^ 79 : 73;
    }

    public static int RaceArray(int x)
    {
        var a = new TaskCompletionSource<int>();
        var b = new TaskCompletionSource<int>();
        var parents = new[] { a.Task, b.Task, a.Task };
        var race = Task.WhenAny<int>(parents);
        parents[1] = null;
        if (race.IsCompleted) return 83;
        b.SetCanceled();
        return race.IsCompletedSuccessfully && race.Result == b.Task && race.Result.IsCanceled ? x ^ 89 : 97;
    }

    public static int RaceSpan(int x)
    {
        var a = new TaskCompletionSource<int>();
        var b = new TaskCompletionSource<int>();
        ReadOnlySpan<Task<int>> parents = new[] { Task.FromResult(101), a.Task, b.Task };
        var race = Task.WhenAny<int>(parents.Slice(1));
        if (race.IsCompleted) return 103;
        a.SetException(new InvalidOperationException());
        return race.IsCompletedSuccessfully && race.Result == a.Task && race.Result.IsFaulted ? x ^ 107 : 109;
    }

    public static int RejectEmpty(int x)
    {
        try { return Task.WhenAny<int>(new Task<int>[0]).Result.Result; }
        catch (ArgumentException) { return x ^ 113; }
    }

    public static int RejectNull(int x)
    {
        var tasks = new Task<int>[2];
        tasks[0] = Task.FromResult(x);
        try { return Task.WhenAny<int>(tasks).Result.Result; }
        catch (ArgumentException) { return x ^ 127; }
    }
}
