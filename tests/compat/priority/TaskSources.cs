using System;
using System.Threading.Tasks;

public static class TaskSourcesCases
{
    sealed class Recorder
    {
        public int Calls;
        public int Read(Task<int> parent) => unchecked(parent.GetAwaiter().GetResult() * 17 + ++Calls);
    }

    public static int Result(int x)
    {
        var source = new TaskCompletionSource<int>();
        var task = source.Task;
        var waiter = task.GetAwaiter();
        if (task != source.Task || task.Status != TaskStatus.WaitingForActivation ||
            task.IsCompleted || task.IsCompletedSuccessfully || task.IsCanceled || task.IsFaulted ||
            task.Exception != null || waiter.IsCompleted || task.Wait(0)) return 0;
        source.SetResult(x);
        return task.Status == TaskStatus.RanToCompletion && waiter.IsCompleted && task.Wait(0) &&
               task.Result == x ? waiter.GetResult() ^ 157 : 0;
    }

    public static int Fault(int x)
    {
        var source = new TaskCompletionSource<int>();
        var error = new InvalidOperationException();
        var task = source.Task;
        source.SetException(error);
        if (!task.IsCompleted || !task.IsFaulted || task.IsCanceled || task.Exception.InnerException != error) return 0;
        try { return task.GetAwaiter().GetResult(); }
        catch (InvalidOperationException seen) { return seen == error ? x ^ 43 : 0; }
    }

    public static int Cancel(int x)
    {
        var source = new TaskCompletionSource<int>();
        var task = source.Task;
        source.SetCanceled();
        if (task.Status != TaskStatus.Canceled || task.IsCompletedSuccessfully || !task.IsCanceled ||
            task.IsFaulted || task.Exception != null) return 0;
        try { return task.GetAwaiter().GetResult(); }
        catch (TaskCanceledException) { return x ^ 71; }
    }

    public static int BlockingCancel(int x)
    {
        var source = new TaskCompletionSource<int>();
        source.SetCanceled();
        try { return source.Task.Result; }
        catch (AggregateException ex) { return ex.InnerException is TaskCanceledException ? x ^ 31 : 0; }
    }

    public static int Duplicate(int x)
    {
        var source = new TaskCompletionSource<int>();
        if (!source.TrySetResult(x) || source.TrySetResult(~x) || source.TrySetCanceled() ||
            source.TrySetException(new Exception())) return 0;
        try { source.SetCanceled(); return 0; }
        catch (InvalidOperationException) { return source.Task.Result ^ 73; }
    }

    public static int TryFailure(int x)
    {
        var source = new TaskCompletionSource<int>();
        bool changed = x < 0 ? source.TrySetCanceled() : source.TrySetException(new TaskCanceledException());
        if (!changed || source.TrySetResult(x)) return 0;
        return (source.Task.IsCanceled ? 1 : 0) | (source.Task.IsFaulted ? 2 : 0);
    }

    public static int NullError(int x)
    {
        var source = new TaskCompletionSource<int>();
        try { source.SetException((Exception)null); return 0; }
        catch (ArgumentNullException) { return source.TrySetResult(x) ? source.Task.Result ^ 13 : 0; }
    }

    public static int Configured(int x)
    {
        var source = new TaskCompletionSource<int>();
        var waiter = source.Task.ConfigureAwait(x < 0).GetAwaiter();
        if (waiter.IsCompleted) return 0;
        source.SetResult(x);
        return waiter.IsCompleted ? waiter.GetResult() ^ 19 : 0;
    }

    public static int DeferredChain(int x)
    {
        var source = new TaskCompletionSource<int>();
        var recorder = new Recorder();
        var first = source.Task.ContinueWith(recorder.Read, TaskContinuationOptions.ExecuteSynchronously);
        var last = first.ContinueWith(recorder.Read, TaskContinuationOptions.ExecuteSynchronously);
        if (recorder.Calls != 0 || first.IsCompleted || last.IsCompleted) return 0;
        GC.Collect();
        source.SetResult(x);
        return recorder.Calls == 2 && last.IsCompletedSuccessfully ? last.Result : 0;
    }

    public static int DeferredFault(int x)
    {
        var source = new TaskCompletionSource<int>();
        var child = source.Task.ContinueWith(new Recorder().Read, TaskContinuationOptions.ExecuteSynchronously);
        if (child.IsCompleted) return 0;
        GC.Collect();
        var error = new InvalidOperationException();
        source.SetException(error);
        return child.IsFaulted && child.Exception.InnerException == error ? x ^ 53 : 0;
    }

    public static int ReadyWins(int x)
    {
        var source = new TaskCompletionSource<int>();
        var first = Task.WhenAny(source.Task, Task.FromResult(x));
        source.SetResult(~x);
        return first.GetAwaiter().GetResult().Result;
    }
}
