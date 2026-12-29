using System;
using System.Runtime.CompilerServices;
using System.Threading;
using System.Threading.Tasks;

public static class TaskExec32Cases
{
    private static async ValueTask<int> Add(Task<int> parent)
    {
        int value = await parent;
        await Task.Yield();
        return value + 23;
    }

    private static async ValueTask<int> Immediate(int x)
    {
        return 17 + await ValueTask.FromResult(x);
    }

    private static async ValueTask<int> Configure(Task<int> parent)
    {
        return 11 + await Add(parent).ConfigureAwait(false);
    }

    private static async ValueTask Void(Task parent)
    {
        await parent.ConfigureAwait(false);
        await Task.Yield();
    }

    private static async Task<int> Nested(Task<int> parent)
    {
        int first = await Add(parent);
        await Void(parent);
        return first ^ 17;
    }

    [AsyncMethodBuilder(typeof(PoolingAsyncValueTaskMethodBuilder<>))]
    private static async ValueTask<int> Pooled(Task<int> parent)
    {
        int value = await parent;
        await Task.Yield();
        return value * 7;
    }

    [AsyncMethodBuilder(typeof(PoolingAsyncValueTaskMethodBuilder))]
    private static async ValueTask PooledVoid(Task parent)
    {
        await parent;
        await Task.Yield();
    }

    public static int Inline(int x)
    {
        var value = Immediate(x);
        return value.IsCompletedSuccessfully && value == new ValueTask<int>(x + 17) ? value.Result : -1;
    }

    public static int Deferred(int x)
    {
        var source = new TaskCompletionSource<int>();
        var value = Add(source.Task);
        if (value.IsCompleted) return -1;
        GC.Collect();
        source.SetResult(x);
        return value.AsTask().GetAwaiter().GetResult();
    }

    public static int Configured(int x)
    {
        var source = new TaskCompletionSource<int>();
        var value = Configure(source.Task).AsTask();
        GC.Collect();
        source.SetResult(x);
        return value.Result;
    }

    public static int AwaitNested(int x)
    {
        var source = new TaskCompletionSource<int>(TaskCreationOptions.RunContinuationsAsynchronously);
        var task = Nested(source.Task);
        if (task.IsCompleted) return -1;
        source.SetResult(x);
        GC.Collect();
        return task.Result;
    }

    public static int Failure(int x)
    {
        var source = new TaskCompletionSource<int>();
        var value = Add(source.Task);
        source.SetException(new InvalidOperationException());
        try { return value.AsTask().GetAwaiter().GetResult(); }
        catch (InvalidOperationException) { return x ^ 19; }
    }

    public static int Canceled(int x)
    {
        var source = new TaskCompletionSource();
        var task = Void(source.Task).AsTask();
        var token = new CancellationToken(true);
        source.SetCanceled(token);
        try { task.GetAwaiter().GetResult(); }
        catch (OperationCanceledException e) { return task.IsCanceled && token == e.CancellationToken ? x : -2; }
        return -1;
    }

    public static int Pool(int x)
    {
        var source = new TaskCompletionSource<int>();
        var value = Pooled(source.Task).AsTask();
        GC.Collect();
        source.SetResult(x);
        return value.Result;
    }

    public static int PoolPlain(int x)
    {
        var source = new TaskCompletionSource();
        var task = PooledVoid(source.Task).AsTask();
        source.SetResult();
        task.GetAwaiter().GetResult();
        return task.IsCompletedSuccessfully ? x : -1;
    }

    public static int PoolFailure(int x)
    {
        var source = new TaskCompletionSource<int>();
        var task = Pooled(source.Task).AsTask();
        source.SetException(new ArgumentException());
        try { return task.GetAwaiter().GetResult(); }
        catch (ArgumentException) { return task.IsFaulted ? x ^ 21 : -1; }
    }

    public static int PoolCanceled(int x)
    {
        var source = new TaskCompletionSource();
        var task = PooledVoid(source.Task).AsTask();
        source.SetCanceled();
        try { task.Wait(); }
        catch (AggregateException) { return task.IsCanceled ? x ^ 31 : -1; }
        return -2;
    }
}

public static class TaskExecVoid32Cases
{
    private static async void Signal(TaskCompletionSource<int> output)
    {
        await Task.Yield();
        int value = await Task.FromResult(41).ConfigureAwait(ConfigureAwaitOptions.ForceYielding);
        output.SetResult(value);
    }

    private static async void Done(TaskCompletionSource output)
    {
        await Task.Yield();
        output.SetResult();
    }

    private static async void Recover(TaskCompletionSource<int> output)
    {
        try
        {
            await Task.Yield();
            await Task.FromException(new InvalidOperationException());
            output.SetResult(0);
        }
        catch (InvalidOperationException) { output.SetResult(43); }
    }

    public static int Wake(int x)
    {
        var signal = new TaskCompletionSource<int>();
        Signal(signal);
        GC.Collect();
        return signal.Task.Result + x;
    }

    public static int Plain(int x)
    {
        var signal = new TaskCompletionSource();
        Done(signal);
        signal.Task.Wait();
        return signal.Task.IsCompletedSuccessfully ? x ^ 53 : -1;
    }

    public static int Handled(int x)
    {
        var signal = new TaskCompletionSource<int>();
        Recover(signal);
        return signal.Task.GetAwaiter().GetResult() + x;
    }

    public static int Builder(int x)
    {
        var builder = AsyncValueTaskMethodBuilder<int>.Create();
        var task = builder.Task;
        if (task.IsCompleted) return -1;
        builder.SetResult(x);
        try { builder.SetResult(4); }
        catch (InvalidOperationException) { return task.Result; }
        return -2;
    }

    public static int BuilderFailure(int x)
    {
        var builder = AsyncValueTaskMethodBuilder.Create();
        var task = builder.Task;
        builder.SetException(new InvalidOperationException());
        try { task.GetAwaiter().GetResult(); }
        catch (InvalidOperationException) { return task.IsFaulted ? x : -1; }
        return -2;
    }
}

public static class TaskExecAdapter32Cases
{
    sealed class Receiver
    {
        public TaskCompletionSource<int> Seen;
        public object Expected;
        public void Complete(IAsyncResult result)
        {
            int flags = result.CompletedSynchronously ? 1 : 0;
            if (result.IsCompleted) flags |= 2;
            if (result.AsyncState == Expected) flags |= 4;
            Seen.SetResult(flags);
        }
        int completed;
        public IAsyncResult Start(int x, AsyncCallback callback, object state)
        {
            var result = TaskToAsyncResult.Begin(Task.FromResult(x), callback, state);
            completed = 13;
            return result;
        }
        public int Read(IAsyncResult result) => TaskToAsyncResult.End<int>(result) + completed;
    }

    public static int Ready(int x)
    {
        object state = new object();
        var target = new Receiver { Seen = new TaskCompletionSource<int>(), Expected = state };
        var original = Task.FromResult(x);
        var result = TaskToAsyncResult.Begin(original, target.Complete, state);
        GC.Collect();
        if (result == original || result.AsyncState != state || !result.CompletedSynchronously) return -1;
        if (TaskToAsyncResult.Unwrap<int>(result) != original || target.Seen.Task.Result != 7) return -2;
        return TaskToAsyncResult.End<int>(result);
    }

    public static int Pending(int x)
    {
        var target = new Receiver { Seen = new TaskCompletionSource<int>() };
        var source = new TaskCompletionSource<int>(TaskCreationOptions.RunContinuationsAsynchronously);
        var result = TaskToAsyncResult.Begin(source.Task, target.Complete, null);
        if (result.IsCompleted || target.Seen.Task.IsCompleted) return -1;
        GC.Collect();
        source.SetResult(x);
        if (target.Seen.Task.Result != 6 || !result.IsCompleted || result.CompletedSynchronously) return -2;
        return TaskToAsyncResult.End<int>(result) ^ 37;
    }

    public static int Plain(int x)
    {
        var source = new TaskCompletionSource();
        var result = TaskToAsyncResult.Begin(source.Task, null, null);
        source.SetResult();
        TaskToAsyncResult.End(result);
        return TaskToAsyncResult.Unwrap(result) == source.Task ? x ^ 43 : -1;
    }

    public static int Factory(int x)
    {
        var target = new Receiver();
        return Task.Factory.FromAsync<int, int>(target.Start, target.Read, x, null).Result;
    }

    public static int Failed(int x)
    {
        var origin = Task.FromException<int>(new InvalidOperationException());
        var result = TaskToAsyncResult.Begin(origin, null, null);
        try { return TaskToAsyncResult.End<int>(result); }
        catch (InvalidOperationException) { return x ^ 47; }
    }

    public static int Canceled(int x)
    {
        var token = new CancellationToken(true);
        var result = TaskToAsyncResult.Begin(Task.FromCanceled(token), null, null);
        try { TaskToAsyncResult.End(result); }
        catch (TaskCanceledException e) { return e.CancellationToken == token ? x : -2; }
        return -1;
    }

    public static int WrongShape(int x)
    {
        var result = TaskToAsyncResult.Begin(Task.CompletedTask, null, null);
        try { return TaskToAsyncResult.Unwrap<int>(result).Result; }
        catch (ArgumentException e) { return e.ParamName == "asyncResult" ? x : -1; }
    }

    public static int BareTask(int x)
    {
        try { return TaskToAsyncResult.End<int>(Task.FromResult(x)); }
        catch (ArgumentException e) { return e.ParamName == "asyncResult" ? x : -1; }
    }

    public static int MissingTask(int x)
    {
        try { TaskToAsyncResult.Begin(null, null, null); }
        catch (ArgumentNullException e) { return e.ParamName == "task" ? x : -1; }
        return -2;
    }

    public static int MissingResult(int x)
    {
        try { TaskToAsyncResult.End(null); }
        catch (ArgumentNullException e) { return e.ParamName == "asyncResult" ? x : -1; }
        return -2;
    }
}

public static class TaskExecObserver32Cases
{
    sealed class Observer
    {
        public TaskCompletionSource<int> Signal;
        public TaskCompletionSource Plain;
        public int Value;
        public void Finish() => Signal.SetResult(Value + 17);
        public void Notify() => Plain.SetResult();
    }

    sealed class State { public int Value; }

    public static int StateEdge(int x)
    {
        var owner = new Observer { Signal = new TaskCompletionSource<int>(new State { Value = x }) };
        GC.Collect();
        var saved = (State)owner.Signal.Task.AsyncState;
        owner.Signal.SetResult(saved.Value);
        return owner.Signal.Task.Result;
    }

    public static int Reassign(int x)
    {
        var owner = new Observer { Signal = new TaskCompletionSource<int>() };
        var alias = owner.Signal;
        owner.Signal = null;
        if (owner.Signal != null) return -1;
        owner.Signal = new TaskCompletionSource<int>();
        alias.SetResult(x);
        if (owner.Signal.Task.IsCompleted) return -2;
        owner.Signal.SetResult(17);
        return owner.Signal.Task.Result + alias.Task.Result;
    }

    public static int Pending(int x)
    {
        var owner = new Observer { Signal = new TaskCompletionSource<int>(), Value = x };
        var source = new TaskCompletionSource<int>(TaskCreationOptions.RunContinuationsAsynchronously);
        source.Task.GetAwaiter().OnCompleted(owner.Finish);
        GC.Collect();
        if (owner.Signal.Task.IsCompleted) return -1;
        source.SetResult(x);
        return owner.Signal.Task.Result;
    }

    public static int PendingFailure(int x)
    {
        var owner = new Observer { Plain = new TaskCompletionSource() };
        var source = new TaskCompletionSource();
        new ValueTask(source.Task).ConfigureAwait(false).GetAwaiter().UnsafeOnCompleted(owner.Notify);
        source.SetException(new InvalidOperationException());
        owner.Plain.Task.Wait();
        return source.Task.IsFaulted ? x : -1;
    }

    public static int NullAction(int x)
    {
        try { Task.FromResult(x).GetAwaiter().OnCompleted(null); }
        catch (ArgumentNullException e) { return e.ParamName == "continuation" ? x : -1; }
        return -2;
    }

    public static int TaskConfiguredUnsafeRegister(int x)
    {
        var observer = new Observer { Signal = new TaskCompletionSource<int>(), Value = x };
        Task.CompletedTask.ConfigureAwait(false).GetAwaiter().UnsafeOnCompleted(observer.Finish);
        return observer.Signal.Task.Result;
    }

    public static int TaskConfiguredRegister(int x)
    {
        var observer = new Observer { Signal = new TaskCompletionSource<int>(), Value = x };
        Task.CompletedTask.ConfigureAwait(false).GetAwaiter().OnCompleted(observer.Finish);
        return observer.Signal.Task.Result;
    }

    public static int TaskUnsafeRegister(int x)
    {
        var observer = new Observer { Signal = new TaskCompletionSource<int>(), Value = x };
        Task.CompletedTask.GetAwaiter().UnsafeOnCompleted(observer.Finish);
        return observer.Signal.Task.Result;
    }

    public static int TaskRegister(int x)
    {
        var observer = new Observer { Signal = new TaskCompletionSource<int>(), Value = x };
        Task.CompletedTask.GetAwaiter().OnCompleted(observer.Finish);
        return observer.Signal.Task.Result;
    }

    public static int TypedConfiguredUnsafeRegister(int x)
    {
        var observer = new Observer { Signal = new TaskCompletionSource<int>(), Value = x };
        Task.FromResult(x).ConfigureAwait(false).GetAwaiter().UnsafeOnCompleted(observer.Finish);
        return observer.Signal.Task.Result;
    }

    public static int TypedConfiguredRegister(int x)
    {
        var observer = new Observer { Signal = new TaskCompletionSource<int>(), Value = x };
        Task.FromResult(x).ConfigureAwait(false).GetAwaiter().OnCompleted(observer.Finish);
        return observer.Signal.Task.Result;
    }

    public static int TypedUnsafeRegister(int x)
    {
        var observer = new Observer { Signal = new TaskCompletionSource<int>(), Value = x };
        Task.FromResult(x).GetAwaiter().UnsafeOnCompleted(observer.Finish);
        return observer.Signal.Task.Result;
    }

    public static int TypedRegister(int x)
    {
        var observer = new Observer { Signal = new TaskCompletionSource<int>(), Value = x };
        Task.FromResult(x).GetAwaiter().OnCompleted(observer.Finish);
        return observer.Signal.Task.Result;
    }

    public static int ValueConfiguredUnsafeRegister(int x)
    {
        var observer = new Observer { Signal = new TaskCompletionSource<int>(), Value = x };
        ValueTask.CompletedTask.ConfigureAwait(false).GetAwaiter().UnsafeOnCompleted(observer.Finish);
        return observer.Signal.Task.Result;
    }

    public static int ValueConfiguredRegister(int x)
    {
        var observer = new Observer { Signal = new TaskCompletionSource<int>(), Value = x };
        ValueTask.CompletedTask.ConfigureAwait(false).GetAwaiter().OnCompleted(observer.Finish);
        return observer.Signal.Task.Result;
    }

    public static int ValueUnsafeRegister(int x)
    {
        var observer = new Observer { Signal = new TaskCompletionSource<int>(), Value = x };
        ValueTask.CompletedTask.GetAwaiter().UnsafeOnCompleted(observer.Finish);
        return observer.Signal.Task.Result;
    }

    public static int ValueRegister(int x)
    {
        var observer = new Observer { Signal = new TaskCompletionSource<int>(), Value = x };
        ValueTask.CompletedTask.GetAwaiter().OnCompleted(observer.Finish);
        return observer.Signal.Task.Result;
    }

    public static int TypedValueConfiguredUnsafeRegister(int x)
    {
        var observer = new Observer { Signal = new TaskCompletionSource<int>(), Value = x };
        ValueTask.FromResult(x).ConfigureAwait(false).GetAwaiter().UnsafeOnCompleted(observer.Finish);
        return observer.Signal.Task.Result;
    }

    public static int TypedValueConfiguredRegister(int x)
    {
        var observer = new Observer { Signal = new TaskCompletionSource<int>(), Value = x };
        ValueTask.FromResult(x).ConfigureAwait(false).GetAwaiter().OnCompleted(observer.Finish);
        return observer.Signal.Task.Result;
    }

    public static int TypedValueUnsafeRegister(int x)
    {
        var observer = new Observer { Signal = new TaskCompletionSource<int>(), Value = x };
        ValueTask.FromResult(x).GetAwaiter().UnsafeOnCompleted(observer.Finish);
        return observer.Signal.Task.Result;
    }

    public static int TypedValueRegister(int x)
    {
        var observer = new Observer { Signal = new TaskCompletionSource<int>(), Value = x };
        ValueTask.FromResult(x).GetAwaiter().OnCompleted(observer.Finish);
        return observer.Signal.Task.Result;
    }

    public static int YieldUnsafeRegister(int x)
    {
        var observer = new Observer { Signal = new TaskCompletionSource<int>(), Value = x };
        Task.Yield().GetAwaiter().UnsafeOnCompleted(observer.Finish);
        return observer.Signal.Task.Result;
    }

    public static int YieldRegister(int x)
    {
        var observer = new Observer { Signal = new TaskCompletionSource<int>(), Value = x };
        Task.Yield().GetAwaiter().OnCompleted(observer.Finish);
        return observer.Signal.Task.Result;
    }
}
