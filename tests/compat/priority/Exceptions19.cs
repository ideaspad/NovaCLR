#nullable disable
using System;
using System.Threading;
using System.Threading.Tasks;

public static class TaskExceptionCases
{
    private static int Hash(string text)
    {
        int hash = 17;
        for (int i = 0; i < text.Length; ++i) hash = unchecked(hash * 31 + text[i]);
        return hash;
    }

    public static int CanceledConstructor(int x)
    {
        var source = new CancellationTokenSource();
        var token = source.Token;
        source.Cancel();
        source.Dispose();
        Task task = x < 0 ? null : x > 0 ? Task.FromCanceled(token) : Task.CompletedTask;
        var error = new TaskCanceledException(task);
        if (error.Task != task || error.InnerException != null) return -1;
        if (error.CancellationToken != (x > 0 ? token : CancellationToken.None)) return -2;
        return Hash(error.Message) ^ error.HResult;
    }

    public static int RejectLive(int x)
    {
        var token = new CancellationTokenSource().Token;
        try
        {
            if (x >= 0) Task.FromCanceled<int>(token);
            else Task.FromCanceled(CancellationToken.None);
        }
        catch (ArgumentOutOfRangeException error) when (error.ParamName == "cancellationToken")
        {
            return Hash(error.Message) ^ error.HResult;
        }
        return -1;
    }

    public static int AwaitCancellation(int x)
    {
        var source = new CancellationTokenSource();
        var token = source.Token;
        source.Cancel();
        var task = Task.FromCanceled<int>(token);
        source.Dispose();
        if (!task.IsCanceled || !task.IsCompleted || task.IsFaulted || task.Exception != null) return -1;
        try { return task.GetAwaiter().GetResult(); }
        catch (TaskCanceledException error) when (error.Task == task)
        {
            return error.CancellationToken == token ? Hash(error.Message) ^ x : -2;
        }
        catch (OperationCanceledException) { return -3; }
    }

    public static int AggregateCancellation(int x)
    {
        var token = new CancellationToken(true);
        var task = Task.FromCanceled<int>(token);
        try
        {
            if (x < 0) task.Wait();
            return task.Result;
        }
        catch (AggregateException outer) when (outer.InnerExceptions.Count == 1)
        {
            try { throw outer.InnerException; }
            catch (TaskCanceledException cause) when (cause.Task == task)
            {
                return cause.CancellationToken == token ? Hash(outer.Message) : -1;
            }
        }
    }

    public static int FaultedCancellation(int x)
    {
        var token = new CancellationToken(x < 0);
        var cause = new TaskCanceledException("fault", null, token);
        var task = Task.FromException<int>(cause);
        if (task.IsCanceled || !task.IsFaulted || task.Exception.InnerException != cause) return -1;
        try { return task.GetAwaiter().GetResult(); }
        catch (OperationCanceledException error) when (error == cause)
        {
            return error.CancellationToken == token && cause.Task == null ? Hash(error.Message) : -2;
        }
    }

    public static int SchedulerCause(int x)
    {
        Exception cause = x < 0 ? null : new InvalidOperationException("inner");
        var original = new TaskSchedulerException(cause);
        var task = Task.FromException<int>(original);
        if (task.Exception.InnerException != original || original.InnerException != cause) return -1;
        try { return task.GetAwaiter().GetResult(); }
        catch (TaskSchedulerException error) when (error == original)
        {
            return Hash(error.Message) ^ error.HResult;
        }
    }

    private static async Task<int> Resume(Task<int> pending)
    {
        return await pending.ConfigureAwait(false);
    }

    public static int WrappedCancellation(int x)
    {
        var source = new CancellationTokenSource();
        var token = source.Token;
        source.Cancel();
        Task<int> input = Task.FromCanceled<int>(token);
        Task<int> wrapped = Resume(input);
        source.Dispose();
        if (!wrapped.IsCanceled || wrapped.IsFaulted || wrapped.Exception != null) return -1;
        try { return wrapped.GetAwaiter().GetResult(); }
        catch (TaskCanceledException error) when (error.Task == input)
        {
            return error.CancellationToken == token ? Hash(error.Message) ^ x : -2;
        }
        catch (OperationCanceledException) { return -3; }
    }

    public static int PendingCancellation(int x)
    {
        var source = new CancellationTokenSource();
        var token = source.Token;
        var pending = new TaskCompletionSource<int>();
        var deferred = Resume(pending.Task);
        if (deferred.IsCompleted) return -1;
        if (x < 0) source.Cancel();
        var original = new OperationCanceledException("requested", token);
        pending.SetException(original);
        source.Dispose();
        if (!pending.Task.IsFaulted || pending.Task.IsCanceled || !deferred.IsCanceled ||
            deferred.IsFaulted || deferred.Exception != null) return -2;
        try { return deferred.GetAwaiter().GetResult(); }
        catch (OperationCanceledException error) when (error == original)
        {
            return error.CancellationToken == token ? Hash(error.Message) ^ x : -3;
        }
    }

    public static int WaitCancellation(int x)
    {
        var source = new CancellationTokenSource();
        var token = source.Token;
        source.Cancel();
        var original = new OperationCanceledException("cancel", token);
        var wrapped = Resume(Task.FromException<int>(original));
        source.Dispose();
        try { wrapped.Wait(); }
        catch (AggregateException group)
        {
            try { throw group.InnerException; }
            catch (TaskCanceledException canceled) when (canceled.Task == wrapped)
            {
                return canceled.CancellationToken == token ? Hash(canceled.Message) ^ x : -1;
            }
        }
        return -2;
    }

    public static int CompletionToken(int x)
    {
        var source = new CancellationTokenSource();
        var token = source.Token;
        if (x < 0) source.Cancel();
        var completion = new TaskCompletionSource<int>();
        if (x <= 0) completion.SetCanceled(token);
        else if (!completion.TrySetCanceled(token)) return -1;
        source.Dispose();
        if (completion.TrySetCanceled(CancellationToken.None)) return -2;
        var task = completion.Task;
        if (!task.IsCanceled || task.Exception != null) return -3;
        try { return task.GetAwaiter().GetResult(); }
        catch (TaskCanceledException error) when (error.Task == task)
        {
            if (error.CancellationToken != token || !token.CanBeCanceled) return -4;
            return error.CancellationToken.IsCancellationRequested ? 1 : 0;
        }
    }
}
