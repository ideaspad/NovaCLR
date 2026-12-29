using System;
using System.IO;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Threading;
using System.Threading.Tasks;

public static class ContextCases
{
    private sealed class Worker
    {
        public int Seed;
        public int Calls;

        public int Inspect()
        {
            Calls++;
            int flags = (SynchronizationContext.Current == null ? 1 : 0)
                | (ExecutionContext.IsFlowSuppressed() ? 2 : 0)
                | (TaskScheduler.Current == TaskScheduler.Default ? 4 : 0)
                | (TaskScheduler.Current.MaximumConcurrencyLevel == 1 ? 8 : 0);
            SynchronizationContext.SetSynchronizationContext(new SynchronizationContext());
            GC.Collect();
            return unchecked(Seed * 31 + flags);
        }

        public int Resume(Task<int> parent) => unchecked(Inspect() ^ parent.Result);

        public int Fail()
        {
            Inspect();
            throw new InvalidOperationException();
        }

        public int Nested()
        {
            int before = TaskScheduler.Current == TaskScheduler.Default ? 1 : 2;
            int next = YieldOnScheduler(Seed).GetAwaiter().GetResult();
            return unchecked(before * 100 + next);
        }
    }

    public static int Queued(int x)
    {
        var owner = new SynchronizationContext();
        SynchronizationContext.SetSynchronizationContext(owner);
        var worker = new Worker { Seed = x };
        try
        {
            var work = Task.Run(worker.Inspect);
            GC.Collect();
            int value = work.GetAwaiter().GetResult();
            return unchecked(value + (SynchronizationContext.Current == owner ? 100 : 200) + worker.Calls);
        }
        finally { SynchronizationContext.SetSynchronizationContext(null); }
    }

    public static int Inline(int x)
    {
        var owner = new SynchronizationContext();
        SynchronizationContext.SetSynchronizationContext(owner);
        var worker = new Worker { Seed = x };
        try
        {
            var task = new Task<int>(worker.Inspect);
            var control = ExecutionContext.SuppressFlow();
            try
            {
                task.RunSynchronously();
                int value = task.GetAwaiter().GetResult();
                if (!ExecutionContext.IsFlowSuppressed()) return -31;
                return unchecked(value + (SynchronizationContext.Current == owner ? 100 : 200) + worker.Calls);
            }
            finally { control.Undo(); }
        }
        finally { SynchronizationContext.SetSynchronizationContext(null); }
    }

    public static int InlineFault(int x)
    {
        var owner = new SynchronizationContext();
        SynchronizationContext.SetSynchronizationContext(owner);
        var worker = new Worker { Seed = x };
        try
        {
            var task = new Task<int>(worker.Fail);
            task.RunSynchronously();
            try { return task.GetAwaiter().GetResult(); }
            catch (InvalidOperationException)
            {
                return (SynchronizationContext.Current == owner ? x : ~x) ^ worker.Calls;
            }
        }
        finally { SynchronizationContext.SetSynchronizationContext(null); }
    }

    public static int ContinueInline(int x)
    {
        var source = new TaskCompletionSource<int>();
        var worker = new Worker { Seed = x };
        var result = source.Task.ContinueWith(worker.Resume, TaskContinuationOptions.ExecuteSynchronously);
        var owner = new SynchronizationContext();
        SynchronizationContext.SetSynchronizationContext(owner);
        var control = ExecutionContext.SuppressFlow();
        try
        {
            GC.Collect();
            source.SetResult(x ^ 41);
            if (!ExecutionContext.IsFlowSuppressed()) return -51;
            int value = result.GetAwaiter().GetResult();
            return unchecked(value + (SynchronizationContext.Current == owner ? 100 : 200) + worker.Calls);
        }
        finally
        {
            control.Undo();
            SynchronizationContext.SetSynchronizationContext(null);
        }
    }

    public static int NoScheduler(int x)
    {
        try { TaskScheduler.FromCurrentSynchronizationContext(); }
        catch (InvalidOperationException) { return x ^ 19; }
        return ~x;
    }

    public static int SchedulerIdentity(int x)
    {
        var sync = new SynchronizationContext();
        SynchronizationContext.SetSynchronizationContext(sync);
        try
        {
            var first = TaskScheduler.FromCurrentSynchronizationContext();
            var second = TaskScheduler.FromCurrentSynchronizationContext();
            var factory = new TaskFactory<int>(first);
            if (first == second || first.Id <= 0 || first.Id == second.Id || first == TaskScheduler.Default) return -10;
            if (factory.Scheduler != first || TaskScheduler.Current != TaskScheduler.Default) return -20;
            return x ^ first.MaximumConcurrencyLevel;
        }
        finally { SynchronizationContext.SetSynchronizationContext(null); }
    }

    public static int SchedulerInline(int x)
    {
        var owner = new SynchronizationContext();
        SynchronizationContext.SetSynchronizationContext(owner);
        var worker = new Worker { Seed = x };
        try
        {
            var scheduler = TaskScheduler.FromCurrentSynchronizationContext();
            var task = new Task<int>(worker.Inspect);
            task.RunSynchronously(scheduler);
            if (TaskScheduler.Current != TaskScheduler.Default) return -1;
            return unchecked(task.Result + (SynchronizationContext.Current == owner ? 100 : 200) + worker.Calls);
        }
        finally { SynchronizationContext.SetSynchronizationContext(null); }
    }

    public static int SchedulerPost(int x)
    {
        var owner = new SynchronizationContext();
        SynchronizationContext.SetSynchronizationContext(owner);
        var worker = new Worker { Seed = x };
        try
        {
            var scheduler = TaskScheduler.FromCurrentSynchronizationContext();
            var other = new SynchronizationContext();
            SynchronizationContext.SetSynchronizationContext(other);
            var task = new Task<int>(worker.Inspect);
            task.RunSynchronously(scheduler);
            if (TaskScheduler.Current != TaskScheduler.Default) return -1;
            return unchecked(task.Result + (SynchronizationContext.Current == other ? 100 : 200) + worker.Calls);
        }
        finally { SynchronizationContext.SetSynchronizationContext(null); }
    }

    public static int SchedulerContinue(int x)
    {
        var first = new SynchronizationContext();
        SynchronizationContext.SetSynchronizationContext(first);
        var worker = new Worker { Seed = x };
        try
        {
            var scheduler = TaskScheduler.FromCurrentSynchronizationContext();
            var source = new TaskCompletionSource<int>();
            var task = source.Task.ContinueWith(worker.Resume, CancellationToken.None,
                TaskContinuationOptions.ExecuteSynchronously, scheduler);
            var other = first.CreateCopy();
            if (x < 0) SynchronizationContext.SetSynchronizationContext(other);
            GC.Collect();
            source.SetResult(x + 91);
            int value = task.GetAwaiter().GetResult();
            var expected = x < 0 ? other : first;
            return unchecked(value + (SynchronizationContext.Current == expected ? 100 : 200) + worker.Calls);
        }
        finally { SynchronizationContext.SetSynchronizationContext(null); }
    }

    private static async Task<int> YieldOnScheduler(int seed)
    {
        await Task.Yield();
        int first = TaskScheduler.Current == TaskScheduler.Default ? 1 : 2;
        await Task.CompletedTask.ConfigureAwait(ConfigureAwaitOptions.ForceYielding);
        int second = TaskScheduler.Current == TaskScheduler.Default ? 1 : 2;
        return unchecked(seed * 31 + 10 * first + second);
    }

    public static int SchedulerAwait(int x)
    {
        var owner = new SynchronizationContext();
        SynchronizationContext.SetSynchronizationContext(owner);
        try
        {
            var task = new Task<int>(new Worker { Seed = x }.Nested);
            task.RunSynchronously(TaskScheduler.FromCurrentSynchronizationContext());
            if (SynchronizationContext.Current != owner) return -1;
            return task.GetAwaiter().GetResult();
        }
        finally { SynchronizationContext.SetSynchronizationContext(null); }
    }

    private static async Task<int> ChangeContext(Task<int> source)
    {
        SynchronizationContext.SetSynchronizationContext(new SynchronizationContext());
        int result = await source;
        int offset = SynchronizationContext.Current == null ? 1 : 2;
        SynchronizationContext.SetSynchronizationContext(null);
        return unchecked(result + offset);
    }

    public static int StartAndRestore(int x)
    {
        var owner = new SynchronizationContext();
        SynchronizationContext.SetSynchronizationContext(owner);
        try
        {
            var source = new TaskCompletionSource<int>();
            var task = ChangeContext(source.Task);
            int before = SynchronizationContext.Current == owner ? 10 : 20;
            if (task.IsCompleted) return -1;
            source.SetResult(x);
            int result = task.GetAwaiter().GetResult();
            return unchecked(result + before + (SynchronizationContext.Current == owner ? 100 : 200));
        }
        finally { SynchronizationContext.SetSynchronizationContext(null); }
    }

    public static int CompleteInline(int x)
    {
        var owner = new SynchronizationContext();
        SynchronizationContext.SetSynchronizationContext(owner);
        try
        {
            int result = ChangeContext(Task.FromResult(x)).GetAwaiter().GetResult();
            return unchecked(result + (SynchronizationContext.Current == owner ? 100 : 200));
        }
        finally { SynchronizationContext.SetSynchronizationContext(null); }
    }

    public static int CompleteDeferred(int x)
    {
        var owner = new SynchronizationContext();
        SynchronizationContext.SetSynchronizationContext(owner);
        try
        {
            var source = new TaskCompletionSource<int>(TaskCreationOptions.RunContinuationsAsynchronously);
            var task = ChangeContext(source.Task);
            int before = SynchronizationContext.Current == owner ? 10 : 20;
            if (task.IsCompleted) return -1;
            source.SetResult(x);
            int result = task.GetAwaiter().GetResult();
            return unchecked(result + before + (SynchronizationContext.Current == owner ? 100 : 200));
        }
        finally { SynchronizationContext.SetSynchronizationContext(null); }
    }

    private static async Task<int> Carry(Task<int> first, Task<int> second)
    {
        var local = new AsyncLocal<int>();
        local.Value = 41;
        int input = await first.ConfigureAwait(false);
        local.Value = unchecked(input ^ local.Value);
        int next = await second;
        return unchecked(31 * local.Value + next);
    }

    public static int Locals(int x)
    {
        var first = new TaskCompletionSource<int>();
        var second = new TaskCompletionSource<int>();
        var before = ExecutionContext.Capture();
        var task = Carry(first.Task, second.Task);
        if (ExecutionContext.Capture() != before || task.IsCompleted) return -1;
        GC.Collect();
        first.SetResult(x);
        if (ExecutionContext.Capture() != before || task.IsCompleted) return -2;
        GC.Collect();
        second.SetResult(x ^ 127);
        if (ExecutionContext.Capture() != before) return -3;
        return task.GetAwaiter().GetResult();
    }

    public static int LocalsDeferred(int x)
    {
        var first = new TaskCompletionSource<int>(TaskCreationOptions.RunContinuationsAsynchronously);
        var second = new TaskCompletionSource<int>();
        var task = Carry(first.Task, second.Task);
        second.SetResult(x ^ 127);
        first.SetResult(x);
        return task.GetAwaiter().GetResult();
    }

    private static async Task<int> Branch(int seed)
    {
        var first = new AsyncLocal<int>();
        var second = new AsyncLocal<int>();
        first.Value = seed;
        second.Value = unchecked(seed * 3 + 71);
        if (seed < 0) ExecutionContext.SuppressFlow();
        await Task.Yield();
        GC.Collect();
        return unchecked(first.Value + second.Value + (ExecutionContext.IsFlowSuppressed() ? 1 : 2));
    }

    public static int Suppressed(int x)
    {
        var before = ExecutionContext.Capture();
        var task = Branch(x);
        int result = task.GetAwaiter().GetResult();
        return ExecutionContext.Capture() == before && !ExecutionContext.IsFlowSuppressed() ? result : ~result;
    }

    private sealed class Observer
    {
        public int Count;
        public TaskCompletionSource<int> Done;

        public void Observe()
        {
            Count++;
            int value = (ExecutionContext.IsFlowSuppressed() ? 1 : 2)
                + (SynchronizationContext.Current == null ? 10 : 20)
                + (TaskScheduler.Current == TaskScheduler.Default ? 100 : 200);
            Done.SetResult(value);
        }

        public void Dispatch() => ContinuePair(Done);

        public void Write()
        {
            Count++;
            SynchronizationContext.SetSynchronizationContext(null);
            ExecutionContext.SuppressFlow();
        }
    }

    private static async void ContinuePair(TaskCompletionSource<int> output)
    {
        await Task.Yield();
        GC.Collect();
        int limit = TaskScheduler.Current.MaximumConcurrencyLevel;
        await Task.CompletedTask.ConfigureAwait(ConfigureAwaitOptions.ForceYielding);
        output.SetResult(TaskScheduler.Current == TaskScheduler.Default ? limit : -limit);
    }

    public static int PairAwait(int x)
    {
        var pair = new ConcurrentExclusiveSchedulerPair(TaskScheduler.Default, 3);
        var scheduler = x < 0 ? pair.ExclusiveScheduler : pair.ConcurrentScheduler;
        var done = new TaskCompletionSource<int>();
        var worker = new Observer { Done = done };
        Task.Factory.StartNew(worker.Dispatch, CancellationToken.None, TaskCreationOptions.None, scheduler).Wait();
        int value = done.Task.GetAwaiter().GetResult();
        pair.Complete();
        pair.Completion.Wait();
        return x ^ value;
    }

    private static int Listen(int x, int kind)
    {
        var source = new TaskCompletionSource<int>();
        var done = new TaskCompletionSource<int>();
        var observer = new Observer { Done = done };
        if (kind == 0) source.Task.GetAwaiter().OnCompleted(observer.Observe);
        else if (kind == 1) source.Task.GetAwaiter().UnsafeOnCompleted(observer.Observe);
        else if (kind == 2) source.Task.ConfigureAwait(false).GetAwaiter().OnCompleted(observer.Observe);
        else source.Task.ConfigureAwait(false).GetAwaiter().UnsafeOnCompleted(observer.Observe);
        GC.Collect();
        var owner = new SynchronizationContext();
        SynchronizationContext.SetSynchronizationContext(owner);
        var control = ExecutionContext.SuppressFlow();
        try
        {
            source.SetResult(x);
            int result = done.Task.GetAwaiter().GetResult();
            if (!ExecutionContext.IsFlowSuppressed() || SynchronizationContext.Current != owner) return -3;
            return unchecked(result + x * 31 + observer.Count);
        }
        finally
        {
            control.Undo();
            SynchronizationContext.SetSynchronizationContext(null);
        }
    }

    public static int Safe(int x) => Listen(x, 0);
    public static int Unsafe(int x) => Listen(x, 1);
    public static int ConfiguredSafe(int x) => Listen(x, 2);
    public static int ConfiguredUnsafe(int x) => Listen(x, 3);

    public static int ObserverWrite(int x)
    {
        var source = new TaskCompletionSource<int>();
        var observer = new Observer();
        if (x < 0) source.Task.GetAwaiter().UnsafeOnCompleted(observer.Write);
        else source.Task.GetAwaiter().OnCompleted(observer.Write);
        var owner = new SynchronizationContext();
        SynchronizationContext.SetSynchronizationContext(owner);
        try
        {
            source.SetResult(x);
            return unchecked(x + observer.Count + (ExecutionContext.IsFlowSuppressed() ? 10 : 20)
                + (SynchronizationContext.Current == owner ? 100 : 200));
        }
        finally
        {
            if (ExecutionContext.IsFlowSuppressed()) ExecutionContext.RestoreFlow();
            SynchronizationContext.SetSynchronizationContext(null);
        }
    }

    private static async Task<int> CarryIdentity(Task<int> source)
    {
        var local = new AsyncLocal<int>();
        local.Value = 67;
        var before = ExecutionContext.Capture();
        var original = SynchronizationContext.Current;
        int result = await source;
        int logical = before == ExecutionContext.Capture() ? 1 : 2;
        int current = original == SynchronizationContext.Current ? 10 : 20;
        return unchecked(result ^ (local.Value + logical + current));
    }

    public static int ContextIdentity(int x)
    {
        var first = new SynchronizationContext();
        SynchronizationContext.SetSynchronizationContext(first);
        try
        {
            var source = new TaskCompletionSource<int>();
            var task = CarryIdentity(source.Task);
            if (x < 0) SynchronizationContext.SetSynchronizationContext(first.CreateCopy());
            GC.Collect();
            source.SetResult(x);
            return task.GetAwaiter().GetResult();
        }
        finally { SynchronizationContext.SetSynchronizationContext(null); }
    }

    private static async Task<int> ObserveFailure(Task<int> source)
    {
        var local = new AsyncLocal<int>();
        local.Value = 29;
        try
        {
            return await source;
        }
        catch (TaskCanceledException)
        {
            return local.Value;
        }
        catch (InvalidOperationException)
        {
            return -local.Value;
        }
        finally
        {
            SynchronizationContext.SetSynchronizationContext(null);
        }
    }

    public static int ResumeFailure(int x)
    {
        var owner = new SynchronizationContext();
        SynchronizationContext.SetSynchronizationContext(owner);
        try
        {
            var source = new TaskCompletionSource<int>();
            var task = ObserveFailure(source.Task);
            if (x < 0) source.SetCanceled();
            else if (x > 0) source.SetException(new InvalidOperationException());
            else source.SetResult(79);
            int value = task.GetAwaiter().GetResult();
            return unchecked(x + value + (SynchronizationContext.Current == owner ? 100 : 200));
        }
        finally { SynchronizationContext.SetSynchronizationContext(null); }
    }

    public static int SchedulerCanceled(int x)
    {
        var owner = new SynchronizationContext();
        SynchronizationContext.SetSynchronizationContext(owner);
        try
        {
            var scheduler = TaskScheduler.FromCurrentSynchronizationContext();
            var worker = new Worker { Seed = x };
            var parent = new TaskCompletionSource<int>();
            var cancel = new CancellationTokenSource();
            var task = parent.Task.ContinueWith(worker.Resume, cancel.Token,
                TaskContinuationOptions.ExecuteSynchronously, scheduler);
            cancel.Cancel();
            GC.Collect();
            parent.SetResult(69);
            return task.IsCanceled && worker.Calls == 0 ? x ^ 37 : ~x;
        }
        finally { SynchronizationContext.SetSynchronizationContext(null); }
    }

    private static async ValueTask<int> CarryValue(Task<int> source)
    {
        var local = new AsyncLocal<int>();
        local.Value = 17;
        int value = await source.ConfigureAwait(false);
        return unchecked(value ^ (local.Value + (ExecutionContext.IsFlowSuppressed() ? 1 : 2)));
    }

    public static int ValueFlow(int x)
    {
        var input = new TaskCompletionSource<int>();
        var value = CarryValue(input.Task);
        if (value.IsCompleted) return -7;
        var control = ExecutionContext.SuppressFlow();
        try
        {
            input.SetResult(x);
            return ExecutionContext.IsFlowSuppressed() ? value.GetAwaiter().GetResult() : -9;
        }
        finally { control.Undo(); }
    }

    private static async Task<int> Producer(Task<int> source)
    {
        int value = await source;
        SynchronizationContext.SetSynchronizationContext(value < 0 ? null : new SynchronizationContext());
        return value;
    }

    private static async Task<int> Consumer(Task<int> source)
    {
        int value = await source;
        return unchecked(value + (SynchronizationContext.Current == null ? 1 : 2));
    }

    public static int NestedCompletion(int x)
    {
        var input = new TaskCompletionSource<int>();
        var chain = Consumer(Producer(input.Task));
        if (x < 0) SynchronizationContext.SetSynchronizationContext(new SynchronizationContext());
        try
        {
            GC.Collect();
            input.SetResult(x);
            int value = chain.GetAwaiter().GetResult();
            return unchecked(value + (SynchronizationContext.Current == null ? 10 : 20));
        }
        finally { SynchronizationContext.SetSynchronizationContext(null); }
    }

    public static int Recovery(int x)
    {
        if (SynchronizationContext.Current != null || ExecutionContext.IsFlowSuppressed()) return ~x;
        return TaskScheduler.Current == TaskScheduler.Default ? x : x ^ 41;
    }
}

public static class Reference
{
    public static void Main()
    {
        using var records = new StreamWriter("machines.tsv");
        foreach (var method in typeof(ContextCases).GetMethods(BindingFlags.NonPublic | BindingFlags.Static))
        {
            var machine = method.GetCustomAttribute<AsyncStateMachineAttribute>()?.StateMachineType;
            if (machine == null) continue;
            var body = machine.GetMethod("MoveNext", BindingFlags.Instance | BindingFlags.NonPublic);
            records.WriteLine($"{method.Name}\t{machine.FullName}::MoveNext\t{body.MetadataToken:X8}");
        }
        foreach (var method in typeof(ContextCases).GetMethods())
        {
            if (method.DeclaringType != typeof(ContextCases) || !method.IsStatic) continue;
            var entry = method.CreateDelegate<Func<int, int>>();
            Console.Write("ContextCases\t" + method.Name);
            foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            {
                Console.Write("\t" + entry(x));
            }
            Console.WriteLine();
        }
    }
}
