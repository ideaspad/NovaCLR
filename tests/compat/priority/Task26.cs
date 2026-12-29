using System;
using System.Collections.Generic;
using System.Threading;
using System.Threading.Tasks;

public static class Task26Cases
{
    public static int NullBeforeTimeout(int x)
    {
        try { Task.WaitAll((Task[])null, -2); }
        catch (ArgumentNullException error) { return error.ParamName == "tasks" ? ~x : x; }
        return 0;
    }

    public static int Delay(int x)
    {
        var a = Task.Delay(0);
        var b = Task.Delay(TimeSpan.FromTicks(9999));
        var c = Task.Delay(0, CancellationToken.None);
        var d = Task.Delay(TimeSpan.Zero, new CancellationToken(true));
        return a == Task.CompletedTask && b == a && c == a && d.IsCanceled ? x ^ 19 : -1;
    }

    public static int DelayCanceled(int x)
    {
        var token = new CancellationToken(true);
        var t = Task.Delay(1000, token);
        try { t.GetAwaiter().GetResult(); }
        catch (TaskCanceledException e) { return e.CancellationToken == token && e.Task == t ? x ^ 21 : -2; }
        return -3;
    }

    public static int DelayInvalid(int x)
    {
        try
        {
            if (x < 0) _ = Task.Delay(-2, new CancellationToken(true));
            else _ = Task.Delay(TimeSpan.FromTicks(-20000));
        }
        catch (ArgumentOutOfRangeException e) { return x ^ e.ParamName.Length; }
        return -4;
    }

    public static int WaitSingle(int x)
    {
        Task t = Task.FromResult(x);
        var token = new CancellationToken(true);
        t.Wait(token);
        if (!t.Wait(0, token) || !t.Wait(TimeSpan.Zero) || !t.Wait(TimeSpan.Zero, CancellationToken.None)) return -5;
        try { t.Wait(TimeSpan.Zero, token); }
        catch (OperationCanceledException e) { return e.CancellationToken == token ? x ^ 23 : -51; }
        return -52;
    }

    public static int WaitPending(int x)
    {
        var source = new TaskCompletionSource<int>();
        var token = new CancellationToken(true);
        if (source.Task.Wait(0, token)) return -6;
        try { source.Task.Wait(token); }
        catch (OperationCanceledException e)
        {
            source.SetResult(x);
            return e.CancellationToken == token ? source.Task.Result ^ 29 : -7;
        }
        return -8;
    }

    public static int WaitInvalid(int x)
    {
        try
        {
            if (x < 0) Task.CompletedTask.Wait(-2);
            else Task.CompletedTask.Wait(TimeSpan.FromTicks(-20000));
        }
        catch (ArgumentOutOfRangeException e) { return x ^ e.ParamName.Length; }
        return -9;
    }

    public static int WaitFault(int x)
    {
        var token = new CancellationToken(true);
        var error = new InvalidOperationException();
        try { Task.FromException(error).Wait(token); }
        catch (AggregateException e) { return e.InnerException == error ? x ^ 31 : -10; }
        return -11;
    }

    public static int All(int x)
    {
        Task[] a = {Task.CompletedTask, Task.FromResult(x)};
        Task.WaitAll(a);
        Task.WaitAll(a, CancellationToken.None);
        Task.WaitAll((IEnumerable<Task>)a, CancellationToken.None);
        Task.WaitAll(a[0], a[1]);
        return Task.WaitAll(a, 0) && Task.WaitAll(a, TimeSpan.Zero) &&
               Task.WaitAll(a, 1, CancellationToken.None) ? x ^ 37 : -12;
    }

    public static int Any(int x)
    {
        var source = new TaskCompletionSource();
        Task[] a = {source.Task, Task.FromResult(x), Task.CompletedTask};
        int i = Task.WaitAny(a) + Task.WaitAny(a, 0) + Task.WaitAny(a, TimeSpan.Zero)
            + Task.WaitAny(a, CancellationToken.None) + Task.WaitAny(a, 1, CancellationToken.None);
        if (Task.WaitAll(a, 0)) return -13;
        source.SetResult();
        return x ^ (i + 10 * Task.WaitAny(a));
    }

    public static int Empty(int x)
    {
        var tasks = new Task[0];
        return Task.WaitAll(tasks, 0) && Task.WaitAny(tasks) == -1 ? x ^ 41 : -14;
    }

    public static int CancellationPriority(int x)
    {
        var token = new CancellationToken(true);
        var tasks = new Task[] {Task.CompletedTask, null};
        try
        {
            if (x < 0) Task.WaitAll(tasks, token);
            else Task.WaitAny(tasks, token);
        }
        catch (OperationCanceledException e) { return e.CancellationToken == token ? x ^ 43 : -15; }
        return -16;
    }

    public static int InvalidArray(int x)
    {
        var tasks = new Task[] {Task.CompletedTask, null};
        try
        {
            if (x < 0) Task.WaitAll(tasks);
            else Task.WaitAny(tasks);
        }
        catch (ArgumentException e) { return x ^ e.ParamName.Length; }
        return -17;
    }

    public static int Faults(int x)
    {
        var error = new InvalidOperationException();
        var failed = Task.FromException(error);
        var canceled = Task.FromCanceled(new CancellationToken(true));
        Task[] tasks = {failed, canceled, failed};
        if (Task.WaitAny(tasks) != 0) return -18;
        try { Task.WaitAll(tasks); }
        catch (AggregateException e)
        {
            return e.InnerException == error && e.InnerExceptions.Count == 3 ? x ^ 47 : -19;
        }
        return -20;
    }

    public static int Timed(int x)
    {
        var result = Task.FromResult(x);
        Task plain = result;
        var token = new CancellationToken(true);
        if (plain.WaitAsync(token) != plain || plain.WaitAsync(TimeSpan.Zero) != plain ||
            plain.WaitAsync(TimeSpan.Zero, token) != plain) return -21;
        return result.WaitAsync(token) == result && result.WaitAsync(TimeSpan.Zero) == result
            ? result.WaitAsync(TimeSpan.Zero, token).Result ^ 53 : -22;
    }

    public static int TimedPending(int x)
    {
        var source = new TaskCompletionSource<int>();
        var task = source.Task;
        if (task.WaitAsync(CancellationToken.None) != task) return -23;
        var timed = task.WaitAsync(TimeSpan.Zero);
        var canceled = task.WaitAsync(TimeSpan.Zero, new CancellationToken(true));
        source.SetResult(x);
        try { _ = timed.GetAwaiter().GetResult(); }
        catch (TimeoutException) { return canceled.IsCanceled && timed.IsFaulted ? task.Result ^ 59 : -24; }
        return -25;
    }

    public static int TimedInvalid(int x)
    {
        try { _ = Task.CompletedTask.WaitAsync(TimeSpan.FromTicks(-20000)); }
        catch (ArgumentOutOfRangeException e) { return x ^ e.ParamName.Length; }
        return -26;
    }

    public static int Lifecycle(int x)
    {
        Task t = Task.FromResult(x);
        if (t.AsyncState != null || t.CreationOptions != TaskCreationOptions.None) return -27;
        t.Dispose();
        try
        {
            if (x < 0) t.Start();
            else t.RunSynchronously();
        }
        catch (InvalidOperationException) { return t.IsCompletedSuccessfully ? x ^ 61 : -28; }
        return -29;
    }

    public static int DisposePending(int x)
    {
        var source = new TaskCompletionSource();
        try { source.Task.Dispose(); }
        catch (InvalidOperationException)
        {
            source.SetResult();
            source.Task.Dispose();
            return source.Task.IsCompleted ? x ^ 67 : -30;
        }
        return -31;
    }
}
