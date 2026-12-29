using System;
using System.Threading;
using System.Threading.Tasks;

public static class TaskGroup32Cases
{
    sealed class Worker
    {
        public int Input;
        public int Count;
        public void Tick() => Count++;
        public int Limit() => TaskScheduler.Current.MaximumConcurrencyLevel;
        public int Current() => TaskScheduler.Current.Id;
        public int Fail() => throw new InvalidOperationException();
        public int Read(Task<int> parent) => parent.Result + Limit();
        public int Hidden() => TaskScheduler.Current == TaskScheduler.Default ? Input : Input + 1;
        public int Run() => Task.Run(Hidden).Result;
        public int Inherit() => Task.Factory.StartNew(Limit).Result;
    }

    public static int Empty(int x)
    {
        var pair = new ConcurrentExclusiveSchedulerPair();
        Task completion = pair.Completion;
        if (completion.IsCompleted || pair.ExclusiveScheduler == pair.ConcurrentScheduler) return -1;
        pair.Complete();
        pair.Complete();
        completion.Wait();
        return pair.Completion == completion && completion.IsCompletedSuccessfully
            ? x + pair.ExclusiveScheduler.MaximumConcurrencyLevel : -2;
    }

    public static int Unlimited(int x)
    {
        var pair = new ConcurrentExclusiveSchedulerPair(TaskScheduler.Default, -1, -1);
        int limit = pair.ConcurrentScheduler.MaximumConcurrencyLevel;
        pair.Complete();
        pair.Completion.Wait();
        return limit + x;
    }

    public static int Serial(int x)
    {
        var pair = new ConcurrentExclusiveSchedulerPair(TaskScheduler.Default, 3, 1);
        var worker = new Worker();
        var factory = new TaskFactory(pair.ExclusiveScheduler);
        var first = factory.StartNew(worker.Tick);
        var second = factory.StartNew(worker.Tick);
        pair.Complete();
        pair.Completion.Wait();
        return first.IsCompletedSuccessfully && second.IsCompletedSuccessfully ? x + worker.Count : -1;
    }

    public static int Current(int x)
    {
        var pair = new ConcurrentExclusiveSchedulerPair(TaskScheduler.Default, 4);
        var worker = new Worker();
        var scheduler = pair.ConcurrentScheduler;
        var a = new Task<int>(worker.Current);
        a.RunSynchronously(scheduler);
        var b = new Task<int>(worker.Limit);
        b.Start(scheduler);
        pair.Complete();
        pair.Completion.Wait();
        return a.Result == scheduler.Id && scheduler.Id != pair.ExclusiveScheduler.Id
            && scheduler.Id != TaskScheduler.Default.Id ? x + b.Result : -1;
    }

    public static int Explicit(int x)
    {
        var pair = new ConcurrentExclusiveSchedulerPair(TaskScheduler.Default, 7);
        var worker = new Worker();
        var first = Task.Factory.StartNew(worker.Limit, default, TaskCreationOptions.None, pair.ExclusiveScheduler);
        Task<int> next = first.ContinueWith(worker.Read, pair.ConcurrentScheduler);
        int result = next.Result;
        pair.Complete();
        pair.Completion.Wait();
        return x + result;
    }

    public static int Hidden(int x)
    {
        var pair = new ConcurrentExclusiveSchedulerPair(TaskScheduler.Default);
        var worker = new Worker { Input = x };
        var task = Task.Factory.StartNew(worker.Hidden, default, TaskCreationOptions.HideScheduler, pair.ExclusiveScheduler);
        pair.Complete();
        pair.Completion.Wait();
        return task.Result + (int)task.CreationOptions;
    }

    public static int Inherit(int x)
    {
        var pair = new ConcurrentExclusiveSchedulerPair(TaskScheduler.Default, 4);
        var worker = new Worker { Input = x };
        int child = new TaskFactory<int>(pair.ConcurrentScheduler).StartNew(worker.Inherit).Result;
        int ordinary = new TaskFactory<int>(pair.ExclusiveScheduler).StartNew(worker.Run).Result;
        pair.Complete();
        pair.Completion.Wait();
        return child + ordinary;
    }

    public static int Failure(int x)
    {
        var pair = new ConcurrentExclusiveSchedulerPair(TaskScheduler.Default);
        var worker = new Worker();
        var faulted = new TaskFactory(pair.ExclusiveScheduler).StartNew(worker.Fail);
        var canceled = new TaskFactory(pair.ConcurrentScheduler).StartNew(worker.Tick, new CancellationToken(true));
        pair.Complete();
        pair.Completion.Wait();
        return faulted.IsFaulted && canceled.IsCanceled && pair.Completion.IsCompletedSuccessfully
            ? x + worker.Count : -1;
    }

    public static int Closed(int x)
    {
        var pair = new ConcurrentExclusiveSchedulerPair();
        var worker = new Worker();
        pair.Complete();
        pair.Completion.Wait();
        int count = 0;
        try { new TaskFactory(pair.ExclusiveScheduler).StartNew(worker.Tick); }
        catch (TaskSchedulerException error) { if (error.InnerException is InvalidOperationException) count++; }
        var task = new Task(worker.Tick);
        try { task.RunSynchronously(pair.ConcurrentScheduler); }
        catch (TaskSchedulerException) { if (task.IsFaulted) count++; }
        var next = Task.FromResult(x).ContinueWith(worker.Read, pair.ConcurrentScheduler);
        if (next.IsFaulted) count++;
        return x + count - worker.Count;
    }

    public static int Guard(int x)
    {
        int n = 0;
        try { new ConcurrentExclusiveSchedulerPair(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "taskScheduler") n++; }
        try { new ConcurrentExclusiveSchedulerPair(TaskScheduler.Default, 0); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "maxConcurrencyLevel") n++; }
        try { new ConcurrentExclusiveSchedulerPair(TaskScheduler.Default, -2, -2); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "maxConcurrencyLevel") n++; }
        try { new ConcurrentExclusiveSchedulerPair(TaskScheduler.Default, -1, 0); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "maxItemsPerTask") n++; }
        return x + n;
    }
}

public static class TaskGroupAttach32Cases
{
    sealed class Worker
    {
        public int Count;
        public void Tick() => Count++;
        public void Fail() => throw new InvalidOperationException();
        public void Parent() => Task.Factory.StartNew(Tick, TaskCreationOptions.AttachedToParent);
        public void Nested() => Task.Factory.StartNew(Parent, TaskCreationOptions.AttachedToParent);
        public void Failure() => Task.Factory.StartNew(Fail, TaskCreationOptions.AttachedToParent);
        public void Ignored()
        {
            Task.Factory.StartNew(Tick, TaskCreationOptions.AttachedToParent);
            Task.Factory.StartNew(Fail, TaskCreationOptions.AttachedToParent);
        }
        public void Observed()
        {
            var child = Task.Factory.StartNew(Fail, TaskCreationOptions.AttachedToParent);
            try { child.Wait(); }
            catch (AggregateException) { Count++; }
        }
        public int Mixed()
        {
            Task.Factory.StartNew(Tick, TaskCreationOptions.AttachedToParent);
            var canceled = new Task(Tick, new CancellationToken(true), TaskCreationOptions.AttachedToParent);
            return canceled.IsCanceled ? 19 : 0;
        }
        public int Promise()
        {
            var source = new TaskCompletionSource<int>(TaskCreationOptions.AttachedToParent);
            source.SetException(new InvalidOperationException());
            return 10;
        }
        public int Cold()
        {
            var task = new Task(Tick, TaskCreationOptions.AttachedToParent);
            task.Start();
            return 17;
        }
        public void Then(Task parent) => Tick();
        public void Continuation()
        {
            Task.CompletedTask.ContinueWith(Then, TaskContinuationOptions.AttachedToParent);
        }
        public int Finish(IAsyncResult result) => TaskScheduler.Current.MaximumConcurrencyLevel;
    }

    sealed class Gate
    {
        public TaskCompletionSource<int> Ready = new();
        public TaskCompletionSource<int> Source;
        public int Install()
        {
            Source = new TaskCompletionSource<int>(TaskCreationOptions.AttachedToParent);
            Ready.SetResult(1);
            return 32;
        }
    }

    public static int Pending(int x)
    {
        var gate = new Gate();
        var parent = Task.Factory.StartNew(gate.Install);
        gate.Ready.Task.Wait();
        bool blocked = !parent.Wait(0);
        gate.Source.SetResult(x);
        return blocked ? parent.Result + gate.Source.Task.Result : -1;
    }

    public static int Nested(int x)
    {
        var worker = new Worker();
        var parent = Task.Factory.StartNew(worker.Nested);
        parent.Wait();
        return x + worker.Count;
    }

    public static int Attached(int x)
    {
        var worker = new Worker();
        var task = new Task<int>(worker.Cold);
        task.RunSynchronously();
        return task.Result + x + worker.Count;
    }

    public static int Continuation(int x)
    {
        var worker = new Worker();
        Task.Factory.StartNew(worker.Continuation).Wait();
        return x + worker.Count;
    }

    public static int Mixed(int x)
    {
        var worker = new Worker();
        return x + Task.Factory.StartNew(worker.Mixed).Result + worker.Count;
    }

    public static int Denied(int x)
    {
        var worker = new Worker();
        Task.Run(worker.Failure).Wait();
        return x + 12;
    }

    public static int Faulted(int x)
    {
        var worker = new Worker();
        var task = Task.Factory.StartNew(worker.Ignored);
        try { task.Wait(); }
        catch (AggregateException ex)
        {
            return ex.InnerException is AggregateException && ex.Flatten().InnerException is InvalidOperationException
                ? x + worker.Count : -1;
        }
        return -2;
    }

    public static int Observed(int x)
    {
        var worker = new Worker();
        Task.Factory.StartNew(worker.Observed).Wait();
        return x + worker.Count;
    }

    public static int Promise(int x)
    {
        var worker = new Worker();
        var parent = Task.Factory.StartNew(worker.Promise);
        try { parent.Wait(); }
        catch (AggregateException ex) { return ex.InnerException is AggregateException ? x + 3 : -1; }
        return -2;
    }

    public static int ExceptionArgs(int x)
    {
        var error = new AggregateException(new InvalidOperationException());
        var first = new UnobservedTaskExceptionEventArgs(error);
        var second = new UnobservedTaskExceptionEventArgs(error);
        if (first.Observed || first.Exception != error) return -1;
        first.SetObserved();
        first.SetObserved();
        return first.Observed && !second.Observed ? x + 1 : -2;
    }

    public static int Apm(int x)
    {
        var pair = new ConcurrentExclusiveSchedulerPair(TaskScheduler.Default, 5);
        var worker = new Worker();
        var first = Task<int>.Factory.FromAsync(Task.CompletedTask, worker.Finish,
            TaskCreationOptions.None, pair.ConcurrentScheduler);
        int n = first.Result;
        pair.Complete();
        pair.Completion.Wait();
        return x + n;
    }
}
