using System;
using System.Threading;
using System.Threading.Tasks;

public static class Task32Cases
{
    sealed class Worker
    {
        public int Input;
        public int Count;
        public int LastId;
        public object State;
        public void Tick()
        {
            LastId = Task.CurrentId.GetValueOrDefault();
            Count++;
        }
        public void Visit(object state)
        {
            if (state != State) throw new InvalidOperationException();
            Tick();
        }
        public int Read() { Tick(); return Input ^ 37; }
        public int ReadState(object state) { Visit(state); return Input ^ 41; }
        public int Crash() { Tick(); throw new InvalidOperationException(); }
        public void Observe(Task task) { if (task.IsCompletedSuccessfully) Tick(); }
        public void Inspect(Task<int> task) { Input = task.Result; Tick(); }
        public void ObserveState(Task task, object state) { if (task.IsCompleted) Visit(state); }
        public void InspectState(Task<int> task, object state) { Input = task.Result; Visit(state); }
        public int Measure(Task task) { Observe(task); return Input ^ 43; }
        public int MeasureState(Task task, object state) { ObserveState(task, state); return Input ^ 47; }
        public int Map(Task<int> task) { Inspect(task); return Input ^ 53; }
        public int MapState(Task<int> task, object state) { InspectState(task, state); return Input ^ 59; }
        public void ObserveBatch(Task[] tasks)
        {
            if (tasks.Length == 2 && tasks[0].IsCompleted && tasks[1].IsCompleted) Tick();
        }
        public int MeasureBatch(Task[] tasks) { ObserveBatch(tasks); return Input ^ 67; }
        public void InspectBatch(Task<int>[] tasks)
        {
            Input = unchecked(tasks[0].Result * 31 + tasks[1].Result);
            Tick();
        }
        public int Combine(Task<int>[] tasks) { InspectBatch(tasks); return Input; }
        public int Outer()
        {
            var outer = Task.CurrentId.GetValueOrDefault();
            var inner = Task.Run(Read);
            GC.Collect();
            int answer = inner.Result;
            return LastId != outer && Task.CurrentId.GetValueOrDefault() == outer ? answer : -23;
        }
    }

    public static int Cold(int x)
    {
        var worker = new Worker { Input = x };
        var action = new Task(worker.Tick);
        var function = new Task<int>(worker.Read);
        if (action.Status != TaskStatus.Created || function.Status != TaskStatus.Created || worker.Count != 0)
            return -1;
        GC.Collect();
        action.RunSynchronously();
        if (worker.LastId != action.Id || Task.CurrentId.HasValue) return -2;
        function.Start(TaskScheduler.Default);
        int value = function.Result;
        return worker.LastId == function.Id && worker.Count == 2 ? value : -3;
    }

    public static int Dispatch(int x)
    {
        var worker = new Worker { Input = x };
        var action = Task.Run(worker.Tick);
        action.Wait();
        var result = Task.Run(worker.Read);
        GC.Collect();
        int value = result.GetAwaiter().GetResult();
        return worker.Count == 2 && result.CreationOptions == TaskCreationOptions.DenyChildAttach
            ? value : -4;
    }

    public static int DispatchToken(int x)
    {
        var worker = new Worker { Input = x };
        var token = new CancellationToken(x < 0);
        var first = Task.Run(worker.Tick, token);
        // The two callbacks share a non-atomic counter. Order their updates.
        if (x >= 0) first.Wait();
        var second = Task.Run(worker.Read, token);
        if (x < 0)
        {
            // Task.Run may return before cancellation reaches its terminal state.
            try { first.Wait(); }
            catch (AggregateException) { }
            try { second.Wait(); }
            catch (AggregateException) { }
            return first.IsCanceled && second.IsCanceled && worker.Count == 0 ? x ^ 11 : -5;
        }
        return second.Result ^ worker.Count;
    }

    public static int Fault(int x)
    {
        var worker = new Worker();
        var job = new Task<int>(worker.Crash);
        job.RunSynchronously(TaskScheduler.Current);
        try { return job.Result; }
        catch (AggregateException e)
        {
            try { return job.GetAwaiter().GetResult(); }
            catch (InvalidOperationException error)
            {
                return error == e.InnerException && job.IsFaulted ? x ^ worker.Count : -6;
            }
        }
    }

    public static int Join(int x)
    {
        var a = new Task<int>(new Worker { Input = x }.Read);
        var b = new Task<int>(new Worker { Input = ~x }.Read);
        var all = Task.WhenAll(a, b, a);
        a.Start();
        b.Start();
        GC.Collect();
        int[] values = all.Result;
        return unchecked(values[0] * 31 + values[1] ^ values[2]);
    }

    public static int Pending(int x)
    {
        var worker = new Worker { State = new object() };
        var source = new TaskCompletionSource<int>();
        var cont = source.Task.ContinueWith(worker.MapState, worker.State);
        if (cont.IsCompleted || worker.Count != 0) return -7;
        source.SetResult(x);
        GC.Collect();
        int value = cont.Result;
        return cont.AsyncState == worker.State && worker.Count == 1 ? value : -8;
    }

    public static int Conditional(int x)
    {
        var worker = new Worker { Input = x };
        Task parent = x < 0 ? Task.FromException(new InvalidOperationException()) : Task.CompletedTask;
        var cont = parent.ContinueWith(worker.Measure, TaskContinuationOptions.OnlyOnRanToCompletion);
        if (x < 0) return cont.IsCanceled && worker.Count == 0 ? ~x : -9;
        return cont.Result;
    }

    public static int CancelBeforeStart(int x)
    {
        var source = new CancellationTokenSource();
        var worker = new Worker { Input = x };
        var job = new Task<int>(worker.Read, source.Token);
        source.Cancel();
        try { job.Start(); return -10; }
        catch (InvalidOperationException) { return job.IsCanceled && worker.Count == 0 ? x ^ 13 : -11; }
    }

    public static int CancelContinuation(int x)
    {
        var source = new CancellationTokenSource();
        var parent = new TaskCompletionSource<int>();
        var worker = new Worker();
        var job = parent.Task.ContinueWith(worker.Map, source.Token);
        source.Cancel();
        if (!job.IsCanceled) return -12;
        parent.SetResult(x);
        return worker.Count == 0 ? x ^ 17 : -13;
    }

    public static int ColdPlain(int x)
    {
        var worker = new Worker { Input = x, State = new object() };
        var ct = CancellationToken.None;
        var scheduler = TaskScheduler.Default;
        int result = x;
        var job1 = new Task(worker.Tick);
        job1.Start();
        job1.Wait();
        var job2 = new Task(worker.Tick, ct);
        job2.RunSynchronously();
        job2.Wait();
        var job3 = new Task(worker.Tick, TaskCreationOptions.HideScheduler);
        job3.Start();
        job3.Wait();
        var job4 = new Task(worker.Tick, ct, TaskCreationOptions.DenyChildAttach);
        job4.RunSynchronously();
        job4.Wait();
        var job5 = new Task<int>(worker.Read);
        job5.Start();
        result = unchecked(result * 31 + job5.Result);
        var job6 = new Task<int>(worker.Read, ct);
        job6.RunSynchronously();
        result = unchecked(result * 31 + job6.Result);
        var job7 = new Task<int>(worker.Read, TaskCreationOptions.HideScheduler);
        job7.Start();
        result = unchecked(result * 31 + job7.Result);
        var job8 = new Task<int>(worker.Read, ct, TaskCreationOptions.DenyChildAttach);
        job8.RunSynchronously();
        result = unchecked(result * 31 + job8.Result);
        return worker.Count == 8 ? result ^ worker.Count : -14;
    }

    public static int ColdWithState(int x)
    {
        var worker = new Worker { Input = x, State = new object() };
        var ct = CancellationToken.None;
        var scheduler = TaskScheduler.Default;
        int result = x;
        var job1 = new Task(worker.Visit, worker.State);
        job1.Start();
        job1.Wait();
        if (job1.AsyncState != worker.State) return -101;
        var job2 = new Task(worker.Visit, worker.State, ct);
        job2.RunSynchronously();
        job2.Wait();
        if (job2.AsyncState != worker.State) return -102;
        var job3 = new Task(worker.Visit, worker.State, TaskCreationOptions.HideScheduler);
        job3.Start();
        job3.Wait();
        if (job3.AsyncState != worker.State) return -103;
        var job4 = new Task(worker.Visit, worker.State, ct, TaskCreationOptions.DenyChildAttach);
        job4.RunSynchronously();
        job4.Wait();
        if (job4.AsyncState != worker.State) return -104;
        var job5 = new Task<int>(worker.ReadState, worker.State);
        job5.Start();
        result = unchecked(result * 31 + job5.Result);
        if (job5.AsyncState != worker.State) return -105;
        var job6 = new Task<int>(worker.ReadState, worker.State, ct);
        job6.RunSynchronously();
        result = unchecked(result * 31 + job6.Result);
        if (job6.AsyncState != worker.State) return -106;
        var job7 = new Task<int>(worker.ReadState, worker.State, TaskCreationOptions.HideScheduler);
        job7.Start();
        result = unchecked(result * 31 + job7.Result);
        if (job7.AsyncState != worker.State) return -107;
        var job8 = new Task<int>(worker.ReadState, worker.State, ct, TaskCreationOptions.DenyChildAttach);
        job8.RunSynchronously();
        result = unchecked(result * 31 + job8.Result);
        if (job8.AsyncState != worker.State) return -108;
        return worker.Count == 8 ? result ^ worker.Count : -14;
    }

    public static int FactoryPlain(int x)
    {
        var worker = new Worker { Input = x, State = new object() };
        var ct = CancellationToken.None;
        var scheduler = TaskScheduler.Default;
        int result = x;
        var job1 = Task.Factory.StartNew(worker.Tick);
        job1.Wait();
        var job2 = Task.Factory.StartNew(worker.Tick, ct);
        job2.Wait();
        var job3 = Task.Factory.StartNew(worker.Tick, TaskCreationOptions.HideScheduler);
        job3.Wait();
        var job4 = Task.Factory.StartNew(worker.Tick, ct, TaskCreationOptions.DenyChildAttach, scheduler);
        job4.Wait();
        var job5 = Task.Factory.StartNew(worker.Read);
        result = unchecked(result * 31 + job5.Result);
        var job6 = Task.Factory.StartNew(worker.Read, ct);
        result = unchecked(result * 31 + job6.Result);
        var job7 = Task.Factory.StartNew(worker.Read, TaskCreationOptions.HideScheduler);
        result = unchecked(result * 31 + job7.Result);
        var job8 = Task.Factory.StartNew(worker.Read, ct, TaskCreationOptions.DenyChildAttach, scheduler);
        result = unchecked(result * 31 + job8.Result);
        return worker.Count == 8 ? result ^ worker.Count : -14;
    }

    public static int FactoryWithState(int x)
    {
        var worker = new Worker { Input = x, State = new object() };
        var ct = CancellationToken.None;
        var scheduler = TaskScheduler.Default;
        int result = x;
        var job1 = Task.Factory.StartNew(worker.Visit, worker.State);
        job1.Wait();
        if (job1.AsyncState != worker.State) return -101;
        var job2 = Task.Factory.StartNew(worker.Visit, worker.State, ct);
        job2.Wait();
        if (job2.AsyncState != worker.State) return -102;
        var job3 = Task.Factory.StartNew(worker.Visit, worker.State, TaskCreationOptions.HideScheduler);
        job3.Wait();
        if (job3.AsyncState != worker.State) return -103;
        var job4 = Task.Factory.StartNew(worker.Visit, worker.State, ct, TaskCreationOptions.DenyChildAttach, scheduler);
        job4.Wait();
        if (job4.AsyncState != worker.State) return -104;
        var job5 = Task.Factory.StartNew(worker.ReadState, worker.State);
        result = unchecked(result * 31 + job5.Result);
        if (job5.AsyncState != worker.State) return -105;
        var job6 = Task.Factory.StartNew(worker.ReadState, worker.State, ct);
        result = unchecked(result * 31 + job6.Result);
        if (job6.AsyncState != worker.State) return -106;
        var job7 = Task.Factory.StartNew(worker.ReadState, worker.State, TaskCreationOptions.HideScheduler);
        result = unchecked(result * 31 + job7.Result);
        if (job7.AsyncState != worker.State) return -107;
        var job8 = Task.Factory.StartNew(worker.ReadState, worker.State, ct, TaskCreationOptions.DenyChildAttach, scheduler);
        result = unchecked(result * 31 + job8.Result);
        if (job8.AsyncState != worker.State) return -108;
        return worker.Count == 8 ? result ^ worker.Count : -14;
    }

    public static int TypedFactoryPlain(int x)
    {
        var worker = new Worker { Input = x, State = new object() };
        var ct = CancellationToken.None;
        var scheduler = TaskScheduler.Default;
        int result = x;
        var job1 = Task<int>.Factory.StartNew(worker.Read);
        result = unchecked(result * 31 + job1.Result);
        var job2 = Task<int>.Factory.StartNew(worker.Read, ct);
        result = unchecked(result * 31 + job2.Result);
        var job3 = Task<int>.Factory.StartNew(worker.Read, TaskCreationOptions.HideScheduler);
        result = unchecked(result * 31 + job3.Result);
        var job4 = Task<int>.Factory.StartNew(worker.Read, ct, TaskCreationOptions.DenyChildAttach, scheduler);
        result = unchecked(result * 31 + job4.Result);
        return worker.Count == 4 ? result ^ worker.Count : -14;
    }

    public static int TypedFactoryWithState(int x)
    {
        var worker = new Worker { Input = x, State = new object() };
        var ct = CancellationToken.None;
        var scheduler = TaskScheduler.Default;
        int result = x;
        var job1 = Task<int>.Factory.StartNew(worker.ReadState, worker.State);
        result = unchecked(result * 31 + job1.Result);
        if (job1.AsyncState != worker.State) return -101;
        var job2 = Task<int>.Factory.StartNew(worker.ReadState, worker.State, ct);
        result = unchecked(result * 31 + job2.Result);
        if (job2.AsyncState != worker.State) return -102;
        var job3 = Task<int>.Factory.StartNew(worker.ReadState, worker.State, TaskCreationOptions.HideScheduler);
        result = unchecked(result * 31 + job3.Result);
        if (job3.AsyncState != worker.State) return -103;
        var job4 = Task<int>.Factory.StartNew(worker.ReadState, worker.State, ct, TaskCreationOptions.DenyChildAttach, scheduler);
        result = unchecked(result * 31 + job4.Result);
        if (job4.AsyncState != worker.State) return -104;
        return worker.Count == 4 ? result ^ worker.Count : -14;
    }

    public static int ThenPlain(int x)
    {
        var worker = new Worker { Input = x, State = new object() };
        var ct = CancellationToken.None;
        var scheduler = TaskScheduler.Default;
        var parent = Task.CompletedTask;
        int result = x;
        var job1 = parent.ContinueWith(worker.Observe);
        job1.Wait();
        var job2 = parent.ContinueWith(worker.Observe, ct);
        job2.Wait();
        var job3 = parent.ContinueWith(worker.Observe, scheduler);
        job3.Wait();
        var job4 = parent.ContinueWith(worker.Observe, TaskContinuationOptions.ExecuteSynchronously);
        job4.Wait();
        var job5 = parent.ContinueWith(worker.Observe, ct, TaskContinuationOptions.ExecuteSynchronously, scheduler);
        job5.Wait();
        var job6 = parent.ContinueWith(worker.Measure);
        result = unchecked(result * 31 + job6.Result);
        var job7 = parent.ContinueWith(worker.Measure, ct);
        result = unchecked(result * 31 + job7.Result);
        var job8 = parent.ContinueWith(worker.Measure, scheduler);
        result = unchecked(result * 31 + job8.Result);
        var job9 = parent.ContinueWith(worker.Measure, TaskContinuationOptions.ExecuteSynchronously);
        result = unchecked(result * 31 + job9.Result);
        var job10 = parent.ContinueWith(worker.Measure, ct, TaskContinuationOptions.ExecuteSynchronously, scheduler);
        result = unchecked(result * 31 + job10.Result);
        return worker.Count == 10 ? result ^ worker.Count : -14;
    }

    public static int ThenWithState(int x)
    {
        var worker = new Worker { Input = x, State = new object() };
        var ct = CancellationToken.None;
        var scheduler = TaskScheduler.Default;
        var parent = Task.CompletedTask;
        int result = x;
        var job1 = parent.ContinueWith(worker.ObserveState, worker.State);
        job1.Wait();
        if (job1.AsyncState != worker.State) return -101;
        var job2 = parent.ContinueWith(worker.ObserveState, worker.State, ct);
        job2.Wait();
        if (job2.AsyncState != worker.State) return -102;
        var job3 = parent.ContinueWith(worker.ObserveState, worker.State, scheduler);
        job3.Wait();
        if (job3.AsyncState != worker.State) return -103;
        var job4 = parent.ContinueWith(worker.ObserveState, worker.State, TaskContinuationOptions.ExecuteSynchronously);
        job4.Wait();
        if (job4.AsyncState != worker.State) return -104;
        var job5 = parent.ContinueWith(worker.ObserveState, worker.State, ct, TaskContinuationOptions.ExecuteSynchronously, scheduler);
        job5.Wait();
        if (job5.AsyncState != worker.State) return -105;
        var job6 = parent.ContinueWith(worker.MeasureState, worker.State);
        result = unchecked(result * 31 + job6.Result);
        if (job6.AsyncState != worker.State) return -106;
        var job7 = parent.ContinueWith(worker.MeasureState, worker.State, ct);
        result = unchecked(result * 31 + job7.Result);
        if (job7.AsyncState != worker.State) return -107;
        var job8 = parent.ContinueWith(worker.MeasureState, worker.State, scheduler);
        result = unchecked(result * 31 + job8.Result);
        if (job8.AsyncState != worker.State) return -108;
        var job9 = parent.ContinueWith(worker.MeasureState, worker.State, TaskContinuationOptions.ExecuteSynchronously);
        result = unchecked(result * 31 + job9.Result);
        if (job9.AsyncState != worker.State) return -109;
        var job10 = parent.ContinueWith(worker.MeasureState, worker.State, ct, TaskContinuationOptions.ExecuteSynchronously, scheduler);
        result = unchecked(result * 31 + job10.Result);
        if (job10.AsyncState != worker.State) return -110;
        return worker.Count == 10 ? result ^ worker.Count : -14;
    }

    public static int MapPlain(int x)
    {
        var worker = new Worker { Input = x, State = new object() };
        var ct = CancellationToken.None;
        var scheduler = TaskScheduler.Default;
        var parent = Task.FromResult(x);
        int result = x;
        var job1 = parent.ContinueWith(worker.Inspect);
        job1.Wait();
        var job2 = parent.ContinueWith(worker.Inspect, ct);
        job2.Wait();
        var job3 = parent.ContinueWith(worker.Inspect, scheduler);
        job3.Wait();
        var job4 = parent.ContinueWith(worker.Inspect, TaskContinuationOptions.ExecuteSynchronously);
        job4.Wait();
        var job5 = parent.ContinueWith(worker.Inspect, ct, TaskContinuationOptions.ExecuteSynchronously, scheduler);
        job5.Wait();
        var job6 = parent.ContinueWith(worker.Map);
        result = unchecked(result * 31 + job6.Result);
        var job7 = parent.ContinueWith(worker.Map, ct);
        result = unchecked(result * 31 + job7.Result);
        var job8 = parent.ContinueWith(worker.Map, scheduler);
        result = unchecked(result * 31 + job8.Result);
        var job9 = parent.ContinueWith(worker.Map, TaskContinuationOptions.ExecuteSynchronously);
        result = unchecked(result * 31 + job9.Result);
        var job10 = parent.ContinueWith(worker.Map, ct, TaskContinuationOptions.ExecuteSynchronously, scheduler);
        result = unchecked(result * 31 + job10.Result);
        return worker.Count == 10 ? result ^ worker.Count : -14;
    }

    public static int MapWithState(int x)
    {
        var worker = new Worker { Input = x, State = new object() };
        var ct = CancellationToken.None;
        var scheduler = TaskScheduler.Default;
        var parent = Task.FromResult(x);
        int result = x;
        var job1 = parent.ContinueWith(worker.InspectState, worker.State);
        job1.Wait();
        if (job1.AsyncState != worker.State) return -101;
        var job2 = parent.ContinueWith(worker.InspectState, worker.State, ct);
        job2.Wait();
        if (job2.AsyncState != worker.State) return -102;
        var job3 = parent.ContinueWith(worker.InspectState, worker.State, scheduler);
        job3.Wait();
        if (job3.AsyncState != worker.State) return -103;
        var job4 = parent.ContinueWith(worker.InspectState, worker.State, TaskContinuationOptions.ExecuteSynchronously);
        job4.Wait();
        if (job4.AsyncState != worker.State) return -104;
        var job5 = parent.ContinueWith(worker.InspectState, worker.State, ct, TaskContinuationOptions.ExecuteSynchronously, scheduler);
        job5.Wait();
        if (job5.AsyncState != worker.State) return -105;
        var job6 = parent.ContinueWith(worker.MapState, worker.State);
        result = unchecked(result * 31 + job6.Result);
        if (job6.AsyncState != worker.State) return -106;
        var job7 = parent.ContinueWith(worker.MapState, worker.State, ct);
        result = unchecked(result * 31 + job7.Result);
        if (job7.AsyncState != worker.State) return -107;
        var job8 = parent.ContinueWith(worker.MapState, worker.State, scheduler);
        result = unchecked(result * 31 + job8.Result);
        if (job8.AsyncState != worker.State) return -108;
        var job9 = parent.ContinueWith(worker.MapState, worker.State, TaskContinuationOptions.ExecuteSynchronously);
        result = unchecked(result * 31 + job9.Result);
        if (job9.AsyncState != worker.State) return -109;
        var job10 = parent.ContinueWith(worker.MapState, worker.State, ct, TaskContinuationOptions.ExecuteSynchronously, scheduler);
        result = unchecked(result * 31 + job10.Result);
        if (job10.AsyncState != worker.State) return -110;
        return worker.Count == 10 ? result ^ worker.Count : -14;
    }

    public static int AnyPlain(int x)
    {
        var worker = new Worker { Input = x };
        var ct = CancellationToken.None;
        var scheduler = TaskScheduler.Current;
        var input = new Task[] { Task.FromResult(x), Task.FromResult(~x) };
        int result = x;
        Task.Factory.ContinueWhenAny(input, worker.Observe).Wait();
        Task.Factory.ContinueWhenAny(input, worker.Observe, ct).Wait();
        Task.Factory.ContinueWhenAny(input, worker.Observe, TaskContinuationOptions.ExecuteSynchronously).Wait();
        Task.Factory.ContinueWhenAny(input, worker.Observe, ct, TaskContinuationOptions.ExecuteSynchronously, scheduler).Wait();
        result = unchecked(result * 31 + Task.Factory.ContinueWhenAny<int>(input, worker.Measure).Result);
        result = unchecked(result * 31 + Task.Factory.ContinueWhenAny<int>(input, worker.Measure, ct).Result);
        result = unchecked(result * 31 + Task.Factory.ContinueWhenAny<int>(input, worker.Measure, TaskContinuationOptions.ExecuteSynchronously).Result);
        result = unchecked(result * 31 + Task.Factory.ContinueWhenAny<int>(input, worker.Measure, ct, TaskContinuationOptions.ExecuteSynchronously, scheduler).Result);
        return worker.Count == 8 ? result ^ worker.Count : -15;
    }

    public static int TypedAnyPlain(int x)
    {
        var worker = new Worker { Input = x };
        var ct = CancellationToken.None;
        var scheduler = TaskScheduler.Current;
        var input = new Task[] { Task.FromResult(x), Task.FromResult(~x) };
        int result = x;
        result = unchecked(result * 31 + Task<int>.Factory.ContinueWhenAny(input, worker.Measure).Result);
        result = unchecked(result * 31 + Task<int>.Factory.ContinueWhenAny(input, worker.Measure, ct).Result);
        result = unchecked(result * 31 + Task<int>.Factory.ContinueWhenAny(input, worker.Measure, TaskContinuationOptions.ExecuteSynchronously).Result);
        result = unchecked(result * 31 + Task<int>.Factory.ContinueWhenAny(input, worker.Measure, ct, TaskContinuationOptions.ExecuteSynchronously, scheduler).Result);
        return worker.Count == 4 ? result ^ worker.Count : -15;
    }

    public static int AnyInt(int x)
    {
        var worker = new Worker { Input = x };
        var ct = CancellationToken.None;
        var scheduler = TaskScheduler.Current;
        var input = new Task<int>[] { Task.FromResult(x), Task.FromResult(~x) };
        int result = x;
        Task.Factory.ContinueWhenAny<int>(input, worker.Inspect).Wait();
        Task.Factory.ContinueWhenAny<int>(input, worker.Inspect, ct).Wait();
        Task.Factory.ContinueWhenAny<int>(input, worker.Inspect, TaskContinuationOptions.ExecuteSynchronously).Wait();
        Task.Factory.ContinueWhenAny<int>(input, worker.Inspect, ct, TaskContinuationOptions.ExecuteSynchronously, scheduler).Wait();
        result = unchecked(result * 31 + Task.Factory.ContinueWhenAny<int, int>(input, worker.Map).Result);
        result = unchecked(result * 31 + Task.Factory.ContinueWhenAny<int, int>(input, worker.Map, ct).Result);
        result = unchecked(result * 31 + Task.Factory.ContinueWhenAny<int, int>(input, worker.Map, TaskContinuationOptions.ExecuteSynchronously).Result);
        result = unchecked(result * 31 + Task.Factory.ContinueWhenAny<int, int>(input, worker.Map, ct, TaskContinuationOptions.ExecuteSynchronously, scheduler).Result);
        return worker.Count == 8 ? result ^ worker.Count : -15;
    }

    public static int TypedAnyInt(int x)
    {
        var worker = new Worker { Input = x };
        var ct = CancellationToken.None;
        var scheduler = TaskScheduler.Current;
        var input = new Task<int>[] { Task.FromResult(x), Task.FromResult(~x) };
        int result = x;
        result = unchecked(result * 31 + Task<int>.Factory.ContinueWhenAny<int>(input, worker.Map).Result);
        result = unchecked(result * 31 + Task<int>.Factory.ContinueWhenAny<int>(input, worker.Map, ct).Result);
        result = unchecked(result * 31 + Task<int>.Factory.ContinueWhenAny<int>(input, worker.Map, TaskContinuationOptions.ExecuteSynchronously).Result);
        result = unchecked(result * 31 + Task<int>.Factory.ContinueWhenAny<int>(input, worker.Map, ct, TaskContinuationOptions.ExecuteSynchronously, scheduler).Result);
        return worker.Count == 4 ? result ^ worker.Count : -15;
    }

    public static int AllPlain(int x)
    {
        var worker = new Worker { Input = x };
        var ct = CancellationToken.None;
        var scheduler = TaskScheduler.Current;
        var input = new Task[] { Task.FromResult(x), Task.FromResult(~x) };
        int result = x;
        Task.Factory.ContinueWhenAll(input, worker.ObserveBatch).Wait();
        Task.Factory.ContinueWhenAll(input, worker.ObserveBatch, ct).Wait();
        Task.Factory.ContinueWhenAll(input, worker.ObserveBatch, TaskContinuationOptions.ExecuteSynchronously).Wait();
        Task.Factory.ContinueWhenAll(input, worker.ObserveBatch, ct, TaskContinuationOptions.ExecuteSynchronously, scheduler).Wait();
        result = unchecked(result * 31 + Task.Factory.ContinueWhenAll<int>(input, worker.MeasureBatch).Result);
        result = unchecked(result * 31 + Task.Factory.ContinueWhenAll<int>(input, worker.MeasureBatch, ct).Result);
        result = unchecked(result * 31 + Task.Factory.ContinueWhenAll<int>(input, worker.MeasureBatch, TaskContinuationOptions.ExecuteSynchronously).Result);
        result = unchecked(result * 31 + Task.Factory.ContinueWhenAll<int>(input, worker.MeasureBatch, ct, TaskContinuationOptions.ExecuteSynchronously, scheduler).Result);
        return worker.Count == 8 ? result ^ worker.Count : -15;
    }

    public static int TypedAllPlain(int x)
    {
        var worker = new Worker { Input = x };
        var ct = CancellationToken.None;
        var scheduler = TaskScheduler.Current;
        var input = new Task[] { Task.FromResult(x), Task.FromResult(~x) };
        int result = x;
        result = unchecked(result * 31 + Task<int>.Factory.ContinueWhenAll(input, worker.MeasureBatch).Result);
        result = unchecked(result * 31 + Task<int>.Factory.ContinueWhenAll(input, worker.MeasureBatch, ct).Result);
        result = unchecked(result * 31 + Task<int>.Factory.ContinueWhenAll(input, worker.MeasureBatch, TaskContinuationOptions.ExecuteSynchronously).Result);
        result = unchecked(result * 31 + Task<int>.Factory.ContinueWhenAll(input, worker.MeasureBatch, ct, TaskContinuationOptions.ExecuteSynchronously, scheduler).Result);
        return worker.Count == 4 ? result ^ worker.Count : -15;
    }

    public static int AllInt(int x)
    {
        var worker = new Worker { Input = x };
        var ct = CancellationToken.None;
        var scheduler = TaskScheduler.Current;
        var input = new Task<int>[] { Task.FromResult(x), Task.FromResult(~x) };
        int result = x;
        Task.Factory.ContinueWhenAll<int>(input, worker.InspectBatch).Wait();
        Task.Factory.ContinueWhenAll<int>(input, worker.InspectBatch, ct).Wait();
        Task.Factory.ContinueWhenAll<int>(input, worker.InspectBatch, TaskContinuationOptions.ExecuteSynchronously).Wait();
        Task.Factory.ContinueWhenAll<int>(input, worker.InspectBatch, ct, TaskContinuationOptions.ExecuteSynchronously, scheduler).Wait();
        result = unchecked(result * 31 + Task.Factory.ContinueWhenAll<int, int>(input, worker.Combine).Result);
        result = unchecked(result * 31 + Task.Factory.ContinueWhenAll<int, int>(input, worker.Combine, ct).Result);
        result = unchecked(result * 31 + Task.Factory.ContinueWhenAll<int, int>(input, worker.Combine, TaskContinuationOptions.ExecuteSynchronously).Result);
        result = unchecked(result * 31 + Task.Factory.ContinueWhenAll<int, int>(input, worker.Combine, ct, TaskContinuationOptions.ExecuteSynchronously, scheduler).Result);
        return worker.Count == 8 ? result ^ worker.Count : -15;
    }

    public static int TypedAllInt(int x)
    {
        var worker = new Worker { Input = x };
        var ct = CancellationToken.None;
        var scheduler = TaskScheduler.Current;
        var input = new Task<int>[] { Task.FromResult(x), Task.FromResult(~x) };
        int result = x;
        result = unchecked(result * 31 + Task<int>.Factory.ContinueWhenAll<int>(input, worker.Combine).Result);
        result = unchecked(result * 31 + Task<int>.Factory.ContinueWhenAll<int>(input, worker.Combine, ct).Result);
        result = unchecked(result * 31 + Task<int>.Factory.ContinueWhenAll<int>(input, worker.Combine, TaskContinuationOptions.ExecuteSynchronously).Result);
        result = unchecked(result * 31 + Task<int>.Factory.ContinueWhenAll<int>(input, worker.Combine, ct, TaskContinuationOptions.ExecuteSynchronously, scheduler).Result);
        return worker.Count == 4 ? result ^ worker.Count : -15;
    }

    public static int WaitGroup(int x)
    {
        var worker = new Worker();
        var first = new TaskCompletionSource<int>();
        var last = new TaskCompletionSource<int>();
        var inputs = new Task<int>[] { first.Task, last.Task };
        var group = Task.Factory.ContinueWhenAll<int, int>(inputs, worker.Combine);
        var race = Task<int>.Factory.ContinueWhenAny<int>(inputs, worker.Map);
        inputs[0] = Task.FromResult(73);
        last.SetResult(x);
        int winner = race.Result;
        if (group.IsCompleted) return -21;
        GC.Collect();
        first.SetResult(~x);
        return group.Result ^ winner ^ worker.Count;
    }

    public static int GroupCanceled(int x)
    {
        var worker = new Worker();
        var first = new TaskCompletionSource<int>();
        var c = new CancellationTokenSource();
        var job = Task.Factory.ContinueWhenAll<int, int>(new Task<int>[] {first.Task}, worker.Combine, c.Token);
        c.Cancel();
        if (!job.IsCanceled || worker.Count != 0) return -22;
        first.SetResult(x);
        return x ^ 73;
    }

    public static int Reentrant(int x)
    {
        var job = Task.Run(new Worker { Input = x }.Outer);
        return job.GetAwaiter().GetResult();
    }
}
