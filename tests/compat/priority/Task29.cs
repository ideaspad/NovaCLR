using System;
using System.Threading;
using System.Threading.Tasks;

public static class Task29Cases
{
    public static int DefaultServices(int x)
    {
        var s = TaskScheduler.Current;
        if (s != TaskScheduler.Default || s.Id <= 0 || s.Id != TaskScheduler.Current.Id) return -1;
        if (Task.Factory != Task.Factory || Task<int>.Factory != Task<int>.Factory) return -2;
        if (Task.Factory.Scheduler != null || Task<int>.Factory.Scheduler != null) return -3;
        return s.MaximumConcurrencyLevel ^ x;
    }

    public static int Factories(int x)
    {
        var token = new CancellationToken(x < 0);
        var s = TaskScheduler.Default;
        var a = new TaskFactory(token, TaskCreationOptions.HideScheduler,
            TaskContinuationOptions.ExecuteSynchronously, s);
        var b = new TaskFactory<int>(token, TaskCreationOptions.LongRunning,
            TaskContinuationOptions.LazyCancellation, s);
        GC.Collect();
        if (a.Scheduler != s || b.Scheduler != s) return -1;
        if (a.CancellationToken != token || b.CancellationToken != token) return -2;
        return x ^ (int)a.CreationOptions ^ (int)b.CreationOptions ^
               (int)a.ContinuationOptions ^ (int)b.ContinuationOptions;
    }

    public static int FactoryOverloads(int x)
    {
        var c = new CancellationTokenSource();
        var a = new TaskFactory(c.Token);
        var b = new TaskFactory<int>(c.Token);
        if (x > 0) c.Cancel();
        if (a.CancellationToken.IsCancellationRequested != (x > 0) ||
            b.CancellationToken.IsCancellationRequested != (x > 0)) return -1;
        if (new TaskFactory().Scheduler != null || new TaskFactory<int>().Scheduler != null) return -2;
        if (new TaskFactory(TaskScheduler.Default).Scheduler != TaskScheduler.Current ||
            new TaskFactory<int>(TaskScheduler.Current).Scheduler != TaskScheduler.Default) return -3;
        var f = new TaskFactory(TaskCreationOptions.RunContinuationsAsynchronously, TaskContinuationOptions.HideScheduler);
        var g = new TaskFactory<int>(TaskCreationOptions.AttachedToParent, TaskContinuationOptions.DenyChildAttach);
        return x ^ (int)f.CreationOptions ^ (int)g.CreationOptions ^
               (int)f.ContinuationOptions ^ (int)g.ContinuationOptions;
    }

    public static int InvalidOptions(int x)
    {
        try
        {
            var f = new TaskFactory<int>((TaskCreationOptions)x, TaskContinuationOptions.None);
            return (int)f.CreationOptions;
        }
        catch (ArgumentOutOfRangeException e)
        {
            if (e.ParamName != "creationOptions") return -1;
        }
        try
        {
            new TaskFactory(TaskCreationOptions.None, TaskContinuationOptions.ExecuteSynchronously |
                TaskContinuationOptions.LongRunning);
            return -2;
        }
        catch (ArgumentOutOfRangeException e)
        {
            return e.ParamName == "continuationOptions" ? ~x : -3;
        }
    }

    public static int Clock(int x)
    {
        var provider = TimeProvider.System;
        var canceled = new CancellationToken(true);
        var task = Task.FromResult(x);
        var done = Task.Delay(TimeSpan.Zero, provider);
        if (!done.IsCompletedSuccessfully || !Task.Delay(TimeSpan.Zero, provider, canceled).IsCanceled) return -1;
        if (done.WaitAsync(TimeSpan.Zero, provider, canceled) != done ||
            done.WaitAsync(TimeSpan.Zero, provider) != done) return -2;
        if (task.WaitAsync(TimeSpan.Zero, provider, canceled) != task) return -3;
        return task.WaitAsync(TimeSpan.Zero, provider).Result;
    }

    public static int WaitCancellation(int x)
    {
        var source = new TaskCompletionSource<int>();
        var c = new CancellationTokenSource();
        var task = source.Task.WaitAsync(TimeSpan.FromMilliseconds(-1), TimeProvider.System, c.Token);
        if (x < 0) c.Cancel();
        source.SetResult(x);
        return task.IsCanceled ? ~x : task.Result;
    }

    public static int NullProvider(int x)
    {
        try
        {
            Task.Delay(TimeSpan.FromMilliseconds(-2), null);
            return -1;
        }
        catch (ArgumentNullException e)
        {
            return e.ParamName == "timeProvider" ? ~x : -2;
        }
    }

    public static int NoContext(int x)
    {
        try
        {
            TaskScheduler.FromCurrentSynchronizationContext();
            return -1;
        }
        catch (InvalidOperationException)
        {
            try
            {
                if (x > 0) Task.CompletedTask.Start(TaskScheduler.Current);
                else Task.CompletedTask.RunSynchronously(TaskScheduler.Default);
                return -2;
            }
            catch (InvalidOperationException) { return x; }
        }
    }
}
