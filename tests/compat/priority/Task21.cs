using System;
using System.Collections.Generic;
using System.Threading;
using System.Threading.Tasks;

public static class Task21Cases
{
    public static int Source(int x)
    {
        var source = new TaskCompletionSource();
        Task before = source.Task;
        if (before.IsCompleted || before.Wait(0)) return 1;
        if (!source.TrySetResult() || source.TrySetResult() || source.TrySetCanceled()) return 2;
        before.GetAwaiter().GetResult();
        try { source.SetResult(); }
        catch (InvalidOperationException) { return before == source.Task && before.IsCompletedSuccessfully ? x ^ 3 : 4; }
        return 5;
    }

    public static int Fault(int x)
    {
        var source = new TaskCompletionSource();
        var error = new InvalidOperationException();
        if (!source.TrySetException(error) || source.TrySetResult()) return 7;
        try { source.Task.Wait(); }
        catch (AggregateException aggregate) { return aggregate.InnerException == error ? x ^ 11 : 13; }
        return 17;
    }

    public static int Cancel(int x)
    {
        var source = new TaskCompletionSource();
        var token = new CancellationToken(true);
        if (!source.TrySetCanceled(token) || source.TrySetException(new InvalidOperationException())) return 19;
        try { source.Task.GetAwaiter().GetResult(); }
        catch (TaskCanceledException e) { return e.CancellationToken == token ? x ^ 23 : 29; }
        return 31;
    }

    public static int Snapshot(int x)
    {
        var a = new TaskCompletionSource();
        var b = new TaskCompletionSource<int>();
        Task[] items = { a.Task, b.Task, Task.CompletedTask, a.Task };
        Task all = Task.WhenAll(items);
        items[0] = null;
        items[1] = Task.CompletedTask;
        if (all.IsCompleted) return 37;
        a.SetResult();
        if (all.IsCompleted) return 41;
        GC.Collect();
        b.SetResult(x);
        all.GetAwaiter().GetResult();
        return all.IsCompletedSuccessfully && all != Task.CompletedTask ? b.Task.Result ^ 43 : 47;
    }

    public static int FaultOrder(int x)
    {
        var a = new TaskCompletionSource();
        var b = new TaskCompletionSource();
        var first = new TaskSchedulerException();
        var all = Task.WhenAll(new Task[] { a.Task, b.Task, a.Task });
        b.SetException(first);
        if (all.IsCompleted) return 53;
        a.SetException(new InvalidOperationException());
        if (!all.IsFaulted || all.Exception.InnerException != first) return 59;
        try { all.GetAwaiter().GetResult(); }
        catch (TaskSchedulerException error) { return error == first ? x ^ 61 : 67; }
        return 71;
    }

    public static int CanceledSpan(int x)
    {
        var a = new TaskCompletionSource();
        var all = Task.WhenAll(a.Task, Task.CompletedTask, a.Task);
        if (all.IsCompleted) return 73;
        a.SetCanceled();
        return all.IsCanceled && all.Exception == null ? x ^ 79 : 83;
    }

    public static int Pair(int x)
    {
        var a = new TaskCompletionSource();
        var b = new TaskCompletionSource<int>();
        var any = Task.WhenAny(a.Task, b.Task);
        if (any.IsCompleted) return 89;
        b.SetResult(x);
        if (any.Result != b.Task) return 97;
        a.SetResult();
        return any.GetAwaiter().GetResult() == b.Task ? x ^ 101 : 103;
    }

    public static int AnyArray(int x)
    {
        var a = new TaskCompletionSource();
        var b = new TaskCompletionSource();
        Task[] items = { a.Task, b.Task, b.Task };
        var any = Task.WhenAny(items);
        items[0] = null;
        a.SetException(new InvalidOperationException());
        GC.Collect();
        return any.IsCompletedSuccessfully && any.Result == a.Task && any.Result.IsFaulted ? x ^ 107 : 109;
    }

    public static int Slice(int x)
    {
        var a = new TaskCompletionSource();
        var b = new TaskCompletionSource();
        ReadOnlySpan<Task> items = new Task[] { Task.CompletedTask, a.Task, b.Task };
        var slice = items.Slice(1);
        var any = Task.WhenAny(slice);
        var all = Task.WhenAll(slice);
        if (any.IsCompleted || slice.Length != 2 || slice[1] != b.Task) return 113;
        b.SetCanceled(new CancellationToken(true));
        if (any.Result != b.Task || all.IsCompleted) return 127;
        a.SetResult();
        return all.IsCanceled && any.Result.IsCanceled ? x ^ 131 : 137;
    }

    public static int Empty(int x)
    {
        if (Task.WhenAll(new Task[0]) != Task.CompletedTask) return 139;
        if (Task.WhenAll(ReadOnlySpan<Task>.Empty) != Task.CompletedTask) return 149;
        try { Task.WhenAny(new Task[0]); }
        catch (ArgumentException) { return x ^ 151; }
        return 157;
    }

    public static int Invalid(int x)
    {
        var items = new Task[] { Task.CompletedTask, null, Task.FromResult(x) };
        try { Task.WhenAny(items); }
        catch (ArgumentException)
        {
            try { Task.WhenAll((Task[])null); }
            catch (ArgumentNullException) { return x ^ 163; }
        }
        return 167;
    }

    public static int Immediate(int x)
    {
        var completed = Task.FromResult(x);
        Task[] items = { completed, Task.CompletedTask };
        return Task.WhenAny(items).Result == completed && Task.WhenAll(items).IsCompletedSuccessfully ? x ^ 173 : 179;
    }

    public static int Enumerable(int x)
    {
        var first = new TaskCompletionSource();
        var second = new TaskCompletionSource();
        Task[] inputs = { first.Task, second.Task };
        var any = Task.WhenAny((IEnumerable<Task>)inputs);
        var all = Task.WhenAll((IEnumerable<Task>)inputs);
        inputs[1] = Task.CompletedTask;
        if (any.IsCompleted || all.IsCompleted) return 181;
        second.SetResult();
        if (any.Result != second.Task || all.IsCompleted) return 191;
        first.SetResult();
        return all.IsCompletedSuccessfully ? x ^ 193 : 197;
    }

    public static int EnumerableInt(int x)
    {
        var first = new TaskCompletionSource<int>();
        var second = new TaskCompletionSource<int>();
        var inputs = new[] { first.Task, second.Task };
        var any = Task.WhenAny((IEnumerable<Task<int>>)inputs);
        var all = Task.WhenAll((IEnumerable<Task<int>>)inputs);
        inputs[0] = null;
        second.SetResult(x);
        if (any.Result != second.Task || all.IsCompleted) return 199;
        first.SetResult(211);
        GC.Collect();
        return all.Result[0] == 211 ? all.Result[1] ^ 223 : 227;
    }
}
