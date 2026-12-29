using System;
using System.Collections.Generic;
using System.Threading;
using System.Threading.Tasks;

public static class Worker32Cases
{
    sealed class Counter
    {
        public int Started;
        public int Ended;
        public void Done(IAsyncResult result)
        {
            Ended += result.IsCompleted ? result.AsyncState == null ? 3 : 13 : -1;
            if (result.CompletedSynchronously) Ended += 117;
        }
        public int Finish(IAsyncResult result) { Done(result); return Ended + Started; }
        public int Fault(IAsyncResult result) => throw new InvalidOperationException();
        public int Cancel(IAsyncResult result) => throw new OperationCanceledException();
        public IAsyncResult Throw(AsyncCallback callback, object state) => throw new ArgumentException();

        public IAsyncResult Begin0(AsyncCallback callback, object state)
        {
            Started += 1;
            var result = Task.FromResult(Started);
            callback(result);
            return result;
        }

        public IAsyncResult Begin1(int a, AsyncCallback callback, object state)
        {
            Started += a;
            var result = Task.FromResult(Started);
            callback(result);
            return result;
        }

        public IAsyncResult Begin2(int a, int b, AsyncCallback callback, object state)
        {
            Started += a + b;
            var result = Task.FromResult(Started);
            callback(result);
            return result;
        }

        public IAsyncResult Begin3(int a, int b, int c, AsyncCallback callback, object state)
        {
            Started += a + b + c;
            var result = Task.FromResult(Started);
            callback(result);
            return result;
        }

        public Task ReturnVoid()
        {
            Started++;
            return Task.CompletedTask;
        }
        public Task<int> ReturnValue()
        {
            Started++;
            return Task.FromResult(Started * 29);
        }
        public Task<int> ReturnNull() => null!;
        public Task<int> ReturnFault() => Task.FromException<int>(new ArgumentException());
        public Task<int> ReturnCanceled() => Task.FromCanceled<int>(new CancellationToken(true));
        public Task<int> ThrowFault() => throw new ArgumentException();
    }

    private static async Task<int> Resume()
    {
        await Task.Yield();
        return 17;
    }

    sealed class Pipeline
    {
        public Task<int> Start() => Resume();
    }

    public static int Nested(int x)
    {
        var state = new Counter();
        var a = Task.Run(state.ReturnVoid);
        a.Wait();
        var b = Task.Run(state.ReturnVoid, CancellationToken.None);
        b.GetAwaiter().GetResult();
        var c = Task.Run<int>(state.ReturnValue);
        var first = c.Result;
        var d = Task.Run<int>(state.ReturnValue, CancellationToken.None);
        return first * 31 + d.Result * 7 + state.Started + x;
    }

    public static int YieldChild(int x) => Task.Run<int>(new Pipeline().Start).GetAwaiter().GetResult() ^ x;

    public static int Unwrap(int x)
    {
        var state = new Counter();
        int observed = 0;
        var a = Task.Run<int>(state.ReturnFault);
        var b = Task.Run<int>(state.ReturnCanceled);
        var c = Task.Run<int>(state.ReturnNull);
        var d = Task.Run<int>(state.ThrowFault);
        var e = Task.Run<int>(state.ReturnValue, new CancellationToken(true));
        try { _ = a.GetAwaiter().GetResult(); }
        catch (ArgumentException) { observed |= 1; }
        try { _ = b.GetAwaiter().GetResult(); }
        catch (OperationCanceledException) { observed |= 2; }
        try { _ = c.GetAwaiter().GetResult(); }
        catch (OperationCanceledException) { observed |= 4; }
        try { _ = d.GetAwaiter().GetResult(); }
        catch (ArgumentException) { observed |= 8; }
        if (e.IsCanceled && state.Started == 0) observed |= 16;
        return observed ^ x;
    }

    public static int PlainExisting(int x)
    {
        var state = new Counter();
        var source = new TaskCompletionSource<int>(state);
        var a = Task.Factory.FromAsync(source.Task, state.Done);
        if (a.IsCompleted || state.Ended != 0) return -1;
        GC.Collect();
        source.SetResult(x);
        a.GetAwaiter().GetResult();
        var b = Task.Factory.FromAsync(source.Task, state.Done, TaskCreationOptions.None);
        var c = Task.Factory.FromAsync(source.Task, state.Done, TaskCreationOptions.None, TaskScheduler.Default);
        b.GetAwaiter().GetResult();
        c.GetAwaiter().GetResult();
        return state.Ended + x;
    }

    public static int ResultExisting(int x)
    {
        var state = new Counter();
        var source = new TaskCompletionSource<int>(state);
        var a = Task.Factory.FromAsync<int>(source.Task, state.Finish);
        if (a.IsCompleted || state.Ended != 0) return -1;
        GC.Collect();
        source.SetResult(x);
        a.GetAwaiter().GetResult();
        var b = Task.Factory.FromAsync<int>(source.Task, state.Finish, TaskCreationOptions.None);
        var c = Task.Factory.FromAsync<int>(source.Task, state.Finish, TaskCreationOptions.None, TaskScheduler.Default);
        b.GetAwaiter().GetResult();
        c.GetAwaiter().GetResult();
        return state.Ended + a.Result + b.Result + c.Result + x;
    }

    public static int TypedExisting(int x)
    {
        var state = new Counter();
        var source = new TaskCompletionSource<int>(state);
        var a = Task<int>.Factory.FromAsync(source.Task, state.Finish);
        if (a.IsCompleted || state.Ended != 0) return -1;
        GC.Collect();
        source.SetResult(x);
        a.GetAwaiter().GetResult();
        var b = Task<int>.Factory.FromAsync(source.Task, state.Finish, TaskCreationOptions.None);
        var c = Task<int>.Factory.FromAsync(source.Task, state.Finish, TaskCreationOptions.None, TaskScheduler.Default);
        b.GetAwaiter().GetResult();
        c.GetAwaiter().GetResult();
        return state.Ended + a.Result + b.Result + c.Result + x;
    }

    public static int PlainBegin0(int x)
    {
        var state = new Counter();
        var a = Task.Factory.FromAsync(state.Begin0, state.Done, state);
        var b = Task.Factory.FromAsync(state.Begin0, state.Done, state, TaskCreationOptions.None);
        a.GetAwaiter().GetResult();
        b.GetAwaiter().GetResult();
        int seen = a.AsyncState == null || b.AsyncState == null ? -1 : 11;
        return seen + state.Started * 7 + state.Ended;
    }

    public static int PlainBegin1(int x)
    {
        var state = new Counter();
        var a = Task.Factory.FromAsync<int>(state.Begin1, state.Done, x, state);
        var b = Task.Factory.FromAsync<int>(state.Begin1, state.Done, x, state, TaskCreationOptions.None);
        a.GetAwaiter().GetResult();
        b.GetAwaiter().GetResult();
        int seen = a.AsyncState == null || b.AsyncState == null ? -1 : 11;
        return seen + state.Started * 7 + state.Ended;
    }

    public static int PlainBegin2(int x)
    {
        var state = new Counter();
        var a = Task.Factory.FromAsync<int, int>(state.Begin2, state.Done, x, 3, state);
        var b = Task.Factory.FromAsync<int, int>(state.Begin2, state.Done, x, 3, state, TaskCreationOptions.None);
        a.GetAwaiter().GetResult();
        b.GetAwaiter().GetResult();
        int seen = a.AsyncState == null || b.AsyncState == null ? -1 : 11;
        return seen + state.Started * 7 + state.Ended;
    }

    public static int PlainBegin3(int x)
    {
        var state = new Counter();
        var a = Task.Factory.FromAsync<int, int, int>(state.Begin3, state.Done, x, 3, 5, state);
        var b = Task.Factory.FromAsync<int, int, int>(state.Begin3, state.Done, x, 3, 5, state, TaskCreationOptions.None);
        a.GetAwaiter().GetResult();
        b.GetAwaiter().GetResult();
        int seen = a.AsyncState == null || b.AsyncState == null ? -1 : 11;
        return seen + state.Started * 7 + state.Ended;
    }

    public static int ResultBegin0(int x)
    {
        var state = new Counter();
        var a = Task.Factory.FromAsync<int>(state.Begin0, state.Finish, state);
        var b = Task.Factory.FromAsync<int>(state.Begin0, state.Finish, state, TaskCreationOptions.None);
        a.GetAwaiter().GetResult();
        b.GetAwaiter().GetResult();
        int seen = a.AsyncState == null || b.AsyncState == null ? -1 : 11;
        return seen + state.Started * 7 + state.Ended + a.Result * 31 + b.Result * 13;
    }

    public static int ResultBegin1(int x)
    {
        var state = new Counter();
        var a = Task.Factory.FromAsync<int, int>(state.Begin1, state.Finish, x, state);
        var b = Task.Factory.FromAsync<int, int>(state.Begin1, state.Finish, x, state, TaskCreationOptions.None);
        a.GetAwaiter().GetResult();
        b.GetAwaiter().GetResult();
        int seen = a.AsyncState == null || b.AsyncState == null ? -1 : 11;
        return seen + state.Started * 7 + state.Ended + a.Result * 31 + b.Result * 13;
    }

    public static int ResultBegin2(int x)
    {
        var state = new Counter();
        var a = Task.Factory.FromAsync<int, int, int>(state.Begin2, state.Finish, x, 3, state);
        var b = Task.Factory.FromAsync<int, int, int>(state.Begin2, state.Finish, x, 3, state, TaskCreationOptions.None);
        a.GetAwaiter().GetResult();
        b.GetAwaiter().GetResult();
        int seen = a.AsyncState == null || b.AsyncState == null ? -1 : 11;
        return seen + state.Started * 7 + state.Ended + a.Result * 31 + b.Result * 13;
    }

    public static int ResultBegin3(int x)
    {
        var state = new Counter();
        var a = Task.Factory.FromAsync<int, int, int, int>(state.Begin3, state.Finish, x, 3, 5, state);
        var b = Task.Factory.FromAsync<int, int, int, int>(state.Begin3, state.Finish, x, 3, 5, state, TaskCreationOptions.None);
        a.GetAwaiter().GetResult();
        b.GetAwaiter().GetResult();
        int seen = a.AsyncState == null || b.AsyncState == null ? -1 : 11;
        return seen + state.Started * 7 + state.Ended + a.Result * 31 + b.Result * 13;
    }

    public static int TypedBegin0(int x)
    {
        var state = new Counter();
        var a = Task<int>.Factory.FromAsync(state.Begin0, state.Finish, state);
        var b = Task<int>.Factory.FromAsync(state.Begin0, state.Finish, state, TaskCreationOptions.None);
        a.GetAwaiter().GetResult();
        b.GetAwaiter().GetResult();
        int seen = a.AsyncState == null || b.AsyncState == null ? -1 : 11;
        return seen + state.Started * 7 + state.Ended + a.Result * 31 + b.Result * 13;
    }

    public static int TypedBegin1(int x)
    {
        var state = new Counter();
        var a = Task<int>.Factory.FromAsync<int>(state.Begin1, state.Finish, x, state);
        var b = Task<int>.Factory.FromAsync<int>(state.Begin1, state.Finish, x, state, TaskCreationOptions.None);
        a.GetAwaiter().GetResult();
        b.GetAwaiter().GetResult();
        int seen = a.AsyncState == null || b.AsyncState == null ? -1 : 11;
        return seen + state.Started * 7 + state.Ended + a.Result * 31 + b.Result * 13;
    }

    public static int TypedBegin2(int x)
    {
        var state = new Counter();
        var a = Task<int>.Factory.FromAsync<int, int>(state.Begin2, state.Finish, x, 3, state);
        var b = Task<int>.Factory.FromAsync<int, int>(state.Begin2, state.Finish, x, 3, state, TaskCreationOptions.None);
        a.GetAwaiter().GetResult();
        b.GetAwaiter().GetResult();
        int seen = a.AsyncState == null || b.AsyncState == null ? -1 : 11;
        return seen + state.Started * 7 + state.Ended + a.Result * 31 + b.Result * 13;
    }

    public static int TypedBegin3(int x)
    {
        var state = new Counter();
        var a = Task<int>.Factory.FromAsync<int, int, int>(state.Begin3, state.Finish, x, 3, 5, state);
        var b = Task<int>.Factory.FromAsync<int, int, int>(state.Begin3, state.Finish, x, 3, 5, state, TaskCreationOptions.None);
        a.GetAwaiter().GetResult();
        b.GetAwaiter().GetResult();
        int seen = a.AsyncState == null || b.AsyncState == null ? -1 : 11;
        return seen + state.Started * 7 + state.Ended + a.Result * 31 + b.Result * 13;
    }

    public static int EndErrors(int x)
    {
        var state = new Counter();
        int flags = 0;
        var failed = Task.Factory.FromAsync<int>(Task.CompletedTask, state.Fault);
        var canceled = Task.Factory.FromAsync<int>(state.Begin0, state.Cancel, state);
        try { _ = failed.GetAwaiter().GetResult(); }
        catch (InvalidOperationException) { if (failed.IsFaulted) flags |= 1; }
        try { _ = canceled.GetAwaiter().GetResult(); }
        catch (OperationCanceledException) { if (canceled.IsCanceled) flags |= 2; }
        try { _ = Task.Factory.FromAsync<int>(state.Throw, state.Finish, state); }
        catch (ArgumentException) { flags |= 4; }
        return flags ^ x;
    }
}

public static class WorkerTimer32Cases
{
    private static async Task<int> Pause(int x)
    {
        int saved = x ^ 311;
        await Task.Delay(2);
        return saved + 7;
    }

    public static int AsyncDelay(int x)
    {
        var task = Pause(x);
        GC.Collect();
        int result = task.GetAwaiter().GetResult();
        return task.IsCompletedSuccessfully ? result : -2;
    }

    public static int Deadline(int x)
    {
        var source = new TaskCompletionSource<int>();
        var timed = source.Task.WaitAsync(TimeSpan.FromMilliseconds(2));
        try { return timed.GetAwaiter().GetResult(); }
        catch (TimeoutException)
        {
            source.SetResult(x);
            return timed.IsFaulted ? source.Task.Result + 4 : -1;
        }
    }

    public static int CompleteFirst(int x)
    {
        var source = new TaskCompletionSource<int>();
        var timed = source.Task.WaitAsync(TimeSpan.FromSeconds(30));
        source.SetResult(x * 3);
        return timed.GetAwaiter().GetResult();
    }

    public static int SingleTimeout(int x)
    {
        var source = new TaskCompletionSource<int>();
        if (source.Task.Wait(1)) return -1;
        source.SetResult(x);
        return source.Task.Wait(0) ? x : 1;
    }

    public static int GroupTimeout(int x)
    {
        var source = new TaskCompletionSource<int>();
        var tasks = new Task[] { source.Task, Task.Delay(-1) };
        var winner = Task.WaitAny(tasks, 1);
        var all = Task.WaitAll(tasks, 1);
        source.SetResult(x);
        return all ? -2 : winner * 17 + Task.WaitAny(tasks, 0) + x;
    }

    public static int Race(int x)
    {
        var delayed = Task.Delay(2);
        var never = Task.Delay(-1);
        var tasks = new Task[] { never, delayed };
        var index = Task.WaitAny(tasks);
        return index + (delayed.IsCompleted ? 4 : 0) + x;
    }

    public static int WaitAll(int x)
    {
        Task[] tasks = { Task.Delay(1), Task.Delay(TimeSpan.FromMilliseconds(3)) };
        Task.WaitAll(tasks);
        return tasks[0].IsCompletedSuccessfully && tasks[1].IsCompletedSuccessfully ? x : -1;
    }

    public static int CancelDelay(int x)
    {
        var source = new CancellationTokenSource();
        var delay = Task.Delay(30000, source.Token);
        source.CancelAfter(2);
        try { delay.GetAwaiter().GetResult(); }
        catch (OperationCanceledException e)
        {
            return source.IsCancellationRequested && e.CancellationToken == source.Token && delay.IsCanceled ? x : -1;
        }
        return -2;
    }

    public static int Replaced(int x)
    {
        var source = new CancellationTokenSource();
        source.CancelAfter(30000);
        source.CancelAfter(-1);
        var task = Task.Delay(1, source.Token);
        task.Wait();
        if (source.IsCancellationRequested) return -1;
        source.CancelAfter(TimeSpan.FromMilliseconds(2));
        try { Task.Delay(-1, source.Token).GetAwaiter().GetResult(); }
        catch (OperationCanceledException) { return source.IsCancellationRequested ? x : -2; }
        return -3;
    }

    public static int TimedToken(int x)
    {
        var source = new TaskCompletionSource<int>();
        var tokenSource = new CancellationTokenSource();
        var task = source.Task.WaitAsync(TimeSpan.FromSeconds(30), tokenSource.Token);
        tokenSource.Cancel();
        source.SetResult(x);
        return task.IsCanceled && source.Task.IsCompletedSuccessfully ? source.Task.Result : -1;
    }

    public static int CanceledWait(int x)
    {
        var source = new CancellationTokenSource();
        var task = Task.Delay(-1);
        source.CancelAfter(2);
        try { task.Wait(source.Token); }
        catch (OperationCanceledException e) { return e.CancellationToken == source.Token ? x * 7 : -1; }
        return -2;
    }
}

public static class WorkerSource32Cases
{
    sealed class Listener
    {
        public int Finish(Task<int> parent) => parent.Result + 7;
    }

    private static async Task<int> Read(Task<int> task)
    {
        int got = await task;
        await Task.Yield();
        return got + 17;
    }

    public static int QueuedResume(int x)
    {
        var source = new TaskCompletionSource<int>(TaskCreationOptions.RunContinuationsAsynchronously);
        var task = Read(source.Task);
        GC.Collect();
        source.SetResult(x);
        return source.TrySetResult(1) ? -1 : task.GetAwaiter().GetResult();
    }

    public static int QueuedContinue(int x)
    {
        var source = new TaskCompletionSource<int>(TaskCreationOptions.RunContinuationsAsynchronously);
        var task = source.Task.ContinueWith(new Listener().Finish, TaskContinuationOptions.ExecuteSynchronously);
        source.SetResult(x);
        return task.Result;
    }

    public static int QueuedFailure(int x)
    {
        var source = new TaskCompletionSource<int>(TaskCreationOptions.RunContinuationsAsynchronously);
        var task = Read(source.Task);
        source.SetException(new InvalidOperationException());
        try { return task.GetAwaiter().GetResult(); }
        catch (InvalidOperationException) { return task.IsFaulted ? x * 5 : -1; }
    }

    public static int QueuedCancel(int x)
    {
        var source = new TaskCompletionSource<int>(TaskCreationOptions.RunContinuationsAsynchronously);
        var task = Read(source.Task);
        source.SetCanceled();
        try { return task.GetAwaiter().GetResult(); }
        catch (OperationCanceledException) { return task.IsCanceled ? x * 7 : -1; }
    }
}

public static class WorkerEach32Cases
{
    public static int TypedArray(int x)
    {
        var a = new TaskCompletionSource<int>();
        var b = new TaskCompletionSource<int>();
        var tasks = new[] { a.Task, b.Task, a.Task };
        var stream = Task.WhenEach(tasks);
        var it = stream.GetAsyncEnumerator();
        tasks[0] = Task.FromResult(83);
        if (it.Current != null) return -1;
        var move = it.MoveNextAsync().AsTask();
        if (move.IsCompleted) return -2;
        GC.Collect();
        b.SetResult(x);
        if (!move.GetAwaiter().GetResult() || it.Current != b.Task) return -3;
        a.SetResult(17);
        int result = it.Current.Result;
        while (it.MoveNextAsync().Result) result = result * 3 + it.Current.Result;
        it.DisposeAsync().GetAwaiter().GetResult();
        return it.Current == null && !stream.GetAsyncEnumerator().MoveNextAsync().Result ? result : -4;
    }

    public static int TypedSpan(int x)
    {
        Task<int>[] tasks = { Task.FromResult(x), Task.FromResult(13) };
        var it = Task.WhenEach(new ReadOnlySpan<Task<int>>(tasks)).GetAsyncEnumerator();
        int value = 0;
        while (it.MoveNextAsync().Result) value = value * 11 + it.Current.Result;
        it.DisposeAsync().GetAwaiter().GetResult();
        return value;
    }

    public static int TypedEnumerable(int x)
    {
        var a = new TaskCompletionSource<int>();
        Task<int>[] tasks = { a.Task, Task.FromResult(5) };
        var stream = Task.WhenEach((IEnumerable<Task<int>>)tasks);
        var it = stream.GetAsyncEnumerator();
        var second = stream.GetAsyncEnumerator();
        if (!second.MoveNextAsync().Result || it.MoveNextAsync().Result) return -1;
        int first = second.Current.Result;
        var pending = second.MoveNextAsync().AsTask();
        a.SetResult(x);
        return pending.Result ? first + second.Current.Result : -2;
    }

    public static int PlainArray(int x)
    {
        var pending = new TaskCompletionSource();
        var fault = Task.FromException(new InvalidOperationException());
        var canceled = Task.FromCanceled(new CancellationToken(true));
        var it = Task.WhenEach(new[] { pending.Task, fault, canceled }).GetAsyncEnumerator();
        if (!it.MoveNextAsync().Result || !it.Current.IsFaulted) return -1;
        if (!it.MoveNextAsync().Result || !it.Current.IsCanceled) return -2;
        var move = it.MoveNextAsync().AsTask();
        pending.SetResult();
        if (!move.Result || !it.Current.IsCompletedSuccessfully) return -3;
        it.DisposeAsync().GetAwaiter().GetResult();
        return it.MoveNextAsync().Result ? -4 : x * 13;
    }

    public static int PlainSpan(int x)
    {
        Task[] tasks = { Task.CompletedTask, Task.CompletedTask };
        var it = Task.WhenEach(new ReadOnlySpan<Task>(tasks)).GetAsyncEnumerator();
        int count = 0;
        while (it.MoveNextAsync().Result) count++;
        return count * x;
    }

    public static int Segment(int x)
    {
        Task<int>[] tasks = { null, Task.FromResult(x), null };
        var segment = new ReadOnlySpan<Task<int>>(tasks, 1, 1);
        var it = Task.WhenEach(segment).GetAsyncEnumerator();
        if (!it.MoveNextAsync().AsTask().GetAwaiter().GetResult()) return -1;
        int value = it.Current.Result;
        return it.MoveNextAsync().AsTask().Result ? -2 : value;
    }

    public static int InvalidSegment(int x)
    {
        Task[] tasks = { Task.CompletedTask };
        try { return new ReadOnlySpan<Task>(tasks, 1, 1).Length; }
        catch (ArgumentOutOfRangeException) { return x + 23; }
    }

    public static int PendingRead(int x)
    {
        var source = new TaskCompletionSource<int>();
        var it = Task.WhenEach(new[] { source.Task }).GetAsyncEnumerator();
        var move = it.MoveNextAsync();
        if (move.IsCompleted) return -1;
        try { return move.Result ? -2 : -3; }
        catch (InvalidOperationException)
        {
            source.SetResult(x);
            return x + 17;
        }
    }

    public static int PlainEnumerable(int x)
    {
        var a = new TaskCompletionSource();
        var b = new TaskCompletionSource();
        Task[] tasks = { a.Task, b.Task };
        var it = Task.WhenEach((IEnumerable<Task>)tasks).GetAsyncEnumerator();
        b.SetResult();
        a.SetResult();
        if (!it.MoveNextAsync().Result || it.Current != b.Task) return -1;
        return it.MoveNextAsync().Result && it.Current == a.Task ? x * 17 : -2;
    }

    public static int Empty(int x)
    {
        var it = Task.WhenEach(new Task[0]).GetAsyncEnumerator(new CancellationToken(true));
        return it.MoveNextAsync().Result ? -1 : x ^ 5;
    }

    public static int Missing(int x)
    {
        try { Task.WhenEach(new Task[1]); }
        catch (ArgumentException) { return x ^ 7; }
        return -1;
    }

    public static int MissingArray(int x)
    {
        try { Task.WhenEach((Task[])null); }
        catch (ArgumentNullException) { return x ^ 9; }
        return -1;
    }

    public static int CancelMove(int x)
    {
        var source = new CancellationTokenSource();
        var pending = new TaskCompletionSource<int>();
        var it = Task.WhenEach(new[] { pending.Task }).GetAsyncEnumerator(source.Token);
        var move = it.MoveNextAsync().AsTask();
        source.Cancel();
        pending.SetResult(x);
        try { return move.GetAwaiter().GetResult() ? -1 : -2; }
        catch (TaskCanceledException e) { return e.CancellationToken == source.Token ? x + 31 : -3; }
    }

    public static int PreCanceled(int x)
    {
        var token = new CancellationToken(true);
        var it = Task.WhenEach(new[] { Task.FromResult(x) }).GetAsyncEnumerator(token);
        try { return it.MoveNextAsync().Result ? -1 : -2; }
        catch (TaskCanceledException) { return -3; }
        catch (OperationCanceledException e) { return e.CancellationToken == token ? x + 37 : -4; }
    }
}
