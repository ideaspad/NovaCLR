using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;

sealed class ContextPump : SynchronizationContext
{
    readonly ConcurrentQueue<Action> queue = new();
    public override void Post(SendOrPostCallback callback, object state) =>
        queue.Enqueue(() => callback(state));

    public bool Step()
    {
        if (!queue.TryDequeue(out var callback)) return false;
        callback();
        return true;
    }
}

sealed class Pump : TaskScheduler
{
    readonly Queue<Task> queue = new();
    protected override IEnumerable<Task> GetScheduledTasks() => queue.ToArray();
    protected override void QueueTask(Task task) => queue.Enqueue(task);
    protected override bool TryExecuteTaskInline(Task task, bool queued) => !queued && TryExecuteTask(task);
    public bool Step() => queue.TryDequeue(out Task item) && TryExecuteTask(item);
}

sealed class Workers : TaskScheduler, IDisposable
{
    readonly BlockingCollection<Task> queue = new();
    readonly Thread[] workers;

    public Workers(int count)
    {
        workers = new Thread[count];
        for (int i = 0; i < count; ++i)
        {
            workers[i] = new Thread(() =>
            {
                foreach (var item in queue.GetConsumingEnumerable()) TryExecuteTask(item);
            });
            workers[i].Start();
        }
    }

    protected override IEnumerable<Task> GetScheduledTasks() => queue.ToArray();
    protected override void QueueTask(Task task) => queue.Add(task);
    protected override bool TryExecuteTaskInline(Task task, bool queued) => false;

    public Task<int> Submit(Func<CancellationToken, int> body, CancellationToken token = default)
    {
        return Task.Factory.StartNew(() => body(token), token, TaskCreationOptions.DenyChildAttach, this);
    }

    public void Dispose()
    {
        queue.CompleteAdding();
        foreach (Thread worker in workers) worker.Join();
        queue.Dispose();
    }
}

static class Program
{
    static int Flag(bool value) => value ? 1 : 0;

    static int Matches(Task<int> task, CancellationToken token)
    {
        try { _ = task.GetAwaiter().GetResult(); }
        catch (TaskCanceledException ex) { return Flag(ex.CancellationToken == token); }
        return 0;
    }

    static void Main()
    {
        TaskCompletionSource<int> source = new();
        Pump pump = new();
        string trace = "";
        Task<int> Continue(string label, TaskContinuationOptions options)
        {
            return source.Task.ContinueWith(t =>
            {
                trace += label;
                return t.Result + 1;
            }, CancellationToken.None, options, pump);
        }
        Task<int> a = Continue("A", TaskContinuationOptions.None);
        Task<int> b = Continue("B", TaskContinuationOptions.ExecuteSynchronously);
        Task<int> c = Continue("C", TaskContinuationOptions.None);
        Console.WriteLine($"pending {Flag(source.Task.IsCompleted)} {Flag(a.IsCompleted)}");
        bool first = source.TrySetResult(41);
        Console.WriteLine($"published {Flag(first)} {source.Task.Result} {trace} {b.Result} {Flag(a.IsCompleted)}");
        Console.WriteLine($"duplicate {Flag(source.TrySetResult(99))} {Flag(source.TrySetCanceled())} {Flag(source.TrySetException(new Exception()))} {source.Task.Result}");
        Task<int> d = Continue("D", TaskContinuationOptions.ExecuteSynchronously);
        Task<int> e = Continue("E", TaskContinuationOptions.None);
        Console.WriteLine($"late {trace} {d.Result} {Flag(e.IsCompleted)}");
        while (pump.Step()) Console.WriteLine($"step {trace}");
        Console.WriteLine($"drained {a.Result + c.Result + e.Result}");

        Task<int> failed = source.Task.ContinueWith<int>(_ =>
            throw new InvalidOperationException("child"), CancellationToken.None,
            TaskContinuationOptions.ExecuteSynchronously, pump);
        Console.WriteLine($"child {failed.Status} {failed.Exception.InnerException.Message} {source.Task.Status}");
        TaskCompletionSource<int> canceled = new();
        TaskCompletionSource<int> broken = new();
        TaskCompletionSource<int> last = new();
        Task<int[]> merged = Task.WhenAll(broken.Task, canceled.Task, last.Task);
        Task<Task<int>> race = Task.WhenAny(broken.Task, canceled.Task, last.Task);
        canceled.SetCanceled();
        Console.WriteLine($"winner {race.Status} {race.Result.Status} {Flag(race.Result == canceled.Task)}");
        last.SetException(new Exception("last"));
        Console.WriteLine($"partial {Flag(merged.IsCompleted)}");
        broken.SetException(new Exception[] { new Exception("first"), new Exception("second") });
        Console.WriteLine($"errors {merged.Status} {string.Join(",", merged.Exception.InnerExceptions.Select(ex => ex.Message))}");
        try { merged.GetAwaiter().GetResult(); }
        catch (Exception ex) { Console.WriteLine($"await-fault {ex.Message}"); }
        Task<int[]> canceledAll = Task.WhenAll(canceled.Task, source.Task);
        try { canceledAll.GetAwaiter().GetResult(); }
        catch (TaskCanceledException) { Console.WriteLine($"await-cancel {canceledAll.Status}"); }
        Console.WriteLine($"precompleted {Task.WhenAny(broken.Task, source.Task).Result.Status}");
        TaskCompletionSource<int> left = new();
        TaskCompletionSource<int> right = new();
        Task<int[]> values = Task.WhenAll(left.Task, right.Task, left.Task);
        right.SetResult(-2);
        left.SetResult(3);
        Console.WriteLine($"ordered {string.Join(",", values.Result)}");
        Console.WriteLine($"empty-all {Task.WhenAll(Array.Empty<Task<int>>()).Result.Length}");
        try { _ = Task.WhenAny(Array.Empty<Task<int>>()); }
        catch (ArgumentException) { Console.WriteLine("empty-any rejected"); }
        Cancellation();
        Waiting();
        Scheduling();
        ContextFlow();
        ExecutionContext.Run(ExecutionContext.Capture(), _ => Notifications(), null);
        ExecutionContext.Run(ExecutionContext.Capture(), _ => NotificationBoundaries(), null);
        ExecutionContext.Run(ExecutionContext.Capture(), _ => Synchronization(), null);
        ExecutionContext.Run(ExecutionContext.Capture(), _ => Continuations(), null);
        ExecutionContext.Run(ExecutionContext.Capture(), _ => Uncaptured(), null);
        JoinOrder();
        foreach (bool suppressed in new[] { false, true })
        {
            ExecutionContext.Run(ExecutionContext.Capture(), _ => WorkerAmbient(suppressed), null);
            ExecutionContext.Run(ExecutionContext.Capture(), _ => WorkerNotifications(suppressed), null);
            ExecutionContext.Run(ExecutionContext.Capture(), _ => MixedDispatch(false, suppressed), null);
            ExecutionContext.Run(ExecutionContext.Capture(), _ => MixedDispatch(true, suppressed), null);
        }
        ExecutionContext.Run(ExecutionContext.Capture(), _ => CancelPosted(false), null);
        ExecutionContext.Run(ExecutionContext.Capture(), _ => CancelPosted(true), null);
        ExecutionContext.Run(ExecutionContext.Capture(), _ => ForeignTarget(), null);
        for (int count = 1; count <= 32; ++count)
            foreach (bool capture in new[] { false, true })
                foreach (bool suppress in new[] { false, true })
                    ExecutionContext.Run(ExecutionContext.Capture(), _ =>
                        NestedDispatch(count, capture, suppress), null);
    }

    static void WorkerAmbient(bool suppressStart)
    {
        var local = new AsyncLocal<int>();
        var mark = new SynchronizationContext();
        int Read() => local.Value + 100 * Flag(SynchronizationContext.Current == mark)
            + 1000 * Flag(ExecutionContext.IsFlowSuppressed());
        local.Value = 11;
        Workers pool;
        if (suppressStart)
        {
            using (ExecutionContext.SuppressFlow()) pool = new Workers(1);
        }
        else pool = new Workers(1);
        Task<int> Hidden(Func<int> body)
        {
            using (ExecutionContext.SuppressFlow()) return pool.Submit(_ => body());
        }
        local.Value = 41;
        Task<int> first = Hidden(() =>
        {
            int seen = Read();
            local.Value = 22;
            SynchronizationContext.SetSynchronizationContext(mark);
            return seen;
        });
        Task<int> normal = pool.Submit(_ =>
        {
            int seen = Read();
            local.Value = 23;
            SynchronizationContext.SetSynchronizationContext(null);
            return seen;
        });
        Task<int> failure = pool.Submit(_ =>
        {
            local.Value = 24;
            SynchronizationContext.SetSynchronizationContext(null);
            throw new InvalidOperationException();
        });
        Task<int> restored = Hidden(Read);
        var source = new TaskCompletionSource<int>();
        var pump = new Pump();
        local.Value = 77;
        var flowed = source.Task.ContinueWith(_ =>
        {
            int seen = Read();
            local.Value = 55;
            return seen;
        }, CancellationToken.None, TaskContinuationOptions.ExecuteSynchronously, pump);
        Task<int> direct;
        using (ExecutionContext.SuppressFlow())
            direct = source.Task.ContinueWith(_ =>
            {
                int seen = Read();
                local.Value = 33;
                return seen;
            }, CancellationToken.None, TaskContinuationOptions.ExecuteSynchronously, pump);
        Task<int> fire = Hidden(() => { source.SetResult(1); return Read(); });
        Task<int> after = Hidden(Read);
        Task<int> directFailure = Hidden(() =>
        {
            local.Value = 66;
            SynchronizationContext.SetSynchronizationContext(null);
            throw new ApplicationException();
        });
        Task<int> final = Hidden(Read);
        pool.Dispose();
        Console.WriteLine($"worker-start {Flag(suppressStart)} {first.Result} {normal.Result} {failure.Status} {restored.Result}");
        Console.WriteLine($"worker-inline {flowed.Result} {direct.Result} {fire.Result} {after.Result} {directFailure.Status} {final.Result} {Read()}");
    }

    static void WorkerNotifications(bool suppressStart)
    {
        var changes = new List<string>();
        var local = new AsyncLocal<int>(a =>
            changes.Add($"{a.PreviousValue}>{a.CurrentValue}/{Flag(a.ThreadContextChanged)}"));
        local.Value = 11;
        Workers pool;
        if (suppressStart)
        {
            using (ExecutionContext.SuppressFlow()) pool = new Workers(1);
        }
        else pool = new Workers(1);
        Task<int> hidden;
        using (ExecutionContext.SuppressFlow())
            hidden = pool.Submit(_ =>
            {
                int seen = local.Value;
                local.Value = 22;
                return seen;
            });
        var normal = pool.Submit(_ =>
        {
            int seen = local.Value;
            local.Value = 33;
            return seen;
        });
        pool.Dispose();
        Console.WriteLine($"worker-notify {Flag(suppressStart)} {string.Join(",", changes)} {hidden.Result} {normal.Result}");
    }

    static void MixedDispatch(bool onContext, bool suppressed)
    {
        var pump = new Pump();
        var sync = new ContextPump();
        SynchronizationContext.SetSynchronizationContext(sync);
        TaskScheduler scheduler = onContext ? TaskScheduler.FromCurrentSynchronizationContext() : pump;
        bool Step() => onContext ? sync.Step() : pump.Step();
        var source = new TaskCompletionSource<int>();
        var local = new AsyncLocal<int>();
        int entered = 0, seen = 0;
        bool nested = false;
        local.Value = 11;
        var inline = source.Task.ContinueWith(_ =>
        {
            entered = local.Value;
            local.Value = 24;
            nested = Step();
            return local.Value;
        }, CancellationToken.None, TaskContinuationOptions.ExecuteSynchronously, scheduler);
        local.Value = 35;
        Task<int> Post() => source.Task.ContinueWith(_ =>
        {
            seen = local.Value;
            local.Value = 36;
            return local.Value;
        }, scheduler);
        Task<int> queued;
        if (suppressed)
        {
            using (ExecutionContext.SuppressFlow()) queued = Post();
        }
        else queued = Post();
        local.Value = 46;
        source.SetResult(0);
        bool remaining = Step();
        Console.WriteLine($"dispatch {Flag(onContext)} {Flag(suppressed)} {entered} {Flag(nested)} {seen} {inline.Result} {queued.Result} {Flag(remaining)} {local.Value}");
    }

    static void CancelPosted(bool onContext)
    {
        var pump = new Pump();
        var sync = new ContextPump();
        SynchronizationContext.SetSynchronizationContext(sync);
        TaskScheduler scheduler = onContext ? TaskScheduler.FromCurrentSynchronizationContext() : pump;
        bool Step() => onContext ? sync.Step() : pump.Step();
        using var cancel = new CancellationTokenSource();
        var source = new TaskCompletionSource<int>();
        int calls = 0;
        bool early = false;
        Task<int> queued = null;
        var immediate = source.Task.ContinueWith(_ =>
        {
            cancel.Cancel();
            early = queued.IsCompleted;
            return Step();
        }, CancellationToken.None, TaskContinuationOptions.ExecuteSynchronously, scheduler);
        queued = source.Task.ContinueWith(_ => ++calls, cancel.Token, TaskContinuationOptions.None, scheduler);
        source.SetResult(0);
        bool tail = Step();
        Console.WriteLine($"posted-cancel {Flag(onContext)} {Flag(early)} {Flag(immediate.Result)} {Flag(tail)} {calls} {queued.Status}");
    }

    static void ForeignTarget()
    {
        var sync = new ContextPump();
        var other = new ContextPump();
        var source = new TaskCompletionSource<int>();
        var first = source.Task.ContinueWith(_ => sync.Step(), CancellationToken.None,
            TaskContinuationOptions.ExecuteSynchronously, new Pump());
        SynchronizationContext.SetSynchronizationContext(sync);
        var second = source.Task.ContinueWith(_ => SynchronizationContext.Current == other,
            CancellationToken.None, TaskContinuationOptions.ExecuteSynchronously,
            TaskScheduler.FromCurrentSynchronizationContext());
        SynchronizationContext.SetSynchronizationContext(other);
        source.SetResult(0);
        bool tail = sync.Step();
        Console.WriteLine($"posted-foreign {Flag(first.Result)} {Flag(tail)} {Flag(second.Result)}");
    }

    static void NestedDispatch(int count, bool capture, bool suppress)
    {
        var local = new AsyncLocal<int>();
        var owner = new SynchronizationContext();
        var marker = new SynchronizationContext();
        var pump = new Pump();
        var chain = new TaskCompletionSource<int>[count + 1];
        for (int i = 0; i <= count; ++i) chain[i] = new();
        int sum = 0, first = 0, sync = 0, off = 0, second = 0, cleared = 0;
        for (int i = 0; i < count; ++i)
        {
            int index = i;
            local.Value = 100 + index;
            void Register() => _ = chain[index].Task.ContinueWith(_ =>
            {
                sum += local.Value;
                local.Value = 200 + index;
                SynchronizationContext.SetSynchronizationContext(marker);
                if (suppress)
                {
                    using (ExecutionContext.SuppressFlow()) chain[index + 1].SetResult(index);
                }
                else chain[index + 1].SetResult(index);
                return index;
            }, CancellationToken.None, TaskContinuationOptions.ExecuteSynchronously, pump);
            if (capture) Register();
            else
            {
                using (ExecutionContext.SuppressFlow()) Register();
            }
        }

        using (ExecutionContext.SuppressFlow())
        {
            _ = chain[count].Task.ContinueWith(_ =>
            {
                first = local.Value;
                sync = Flag(SynchronizationContext.Current == marker);
                off = Flag(ExecutionContext.IsFlowSuppressed());
                local.Value = 900;
                SynchronizationContext.SetSynchronizationContext(null);
                return first;
            }, CancellationToken.None, TaskContinuationOptions.ExecuteSynchronously, pump);
            _ = chain[count].Task.ContinueWith(_ =>
            {
                second = local.Value;
                cleared = Flag(SynchronizationContext.Current == null);
                return second;
            }, CancellationToken.None, TaskContinuationOptions.ExecuteSynchronously, pump);
        }

        local.Value = 999;
        SynchronizationContext.SetSynchronizationContext(owner);
        chain[0].SetResult(0);
        if (pump.Step()) throw new InvalidOperationException("nested dispatch was not inline");
        Console.WriteLine($"nested-dispatch {count} {Flag(capture)} {Flag(suppress)} {sum} " +
            $"{first} {sync} {off} {second} {cleared} {local.Value} " +
            $"{Flag(SynchronizationContext.Current == owner)} {Flag(ExecutionContext.IsFlowSuppressed())}");
    }

    static void JoinOrder()
    {
        using CancellationTokenSource a = new(), b = new(), c = new();
        var tokens = new[] { a.Token, b.Token, c.Token };
        string Render(Task task)
        {
            if (!task.IsCompleted) throw new InvalidOperationException("missing join notification");
            try { task.GetAwaiter().GetResult(); return "ok"; }
            catch (OperationCanceledException ex) { return $"c{Array.IndexOf(tokens, ex.CancellationToken)}"; }
            catch (Exception ex)
            {
                return ex.Message + "/" + string.Join(",", task.Exception.InnerExceptions.Select(e => e.Message));
            }
        }

        foreach (string order in new[] { "012", "021", "102", "120", "201", "210" })
        foreach (string mode in new[] { "fff", "cfc", "ccc", "csc", "ssf", "sss" })
        foreach (int ready in new[] { 0, 1, 3 })
        {
            var sources = Enumerable.Range(0, 3).Select(_ => new TaskCompletionSource<int>()).ToArray();
            var inputs = new[] { sources[0].Task, sources[1].Task, sources[2].Task, sources[0].Task };
            void Complete(int step)
            {
                int i = order[step] - '0';
                if (mode[i] == 'c') sources[i].SetCanceled(tokens[i]);
                else if (mode[i] == 'f') sources[i].SetException(new[] { new Exception($"x{i}"), new Exception($"y{i}") });
                else sources[i].SetResult(i);
            }
            for (int step = 0; step < ready; ++step) Complete(step);
            var typed = Task.WhenAll(inputs);
            var plain = Task.WhenAll((Task[])inputs);
            var any = Task.WhenAny(inputs);
            int before = Flag(typed.IsCompleted) + 2 * Flag(plain.IsCompleted) + 4 * Flag(any.IsCompleted);
            for (int step = ready; step < 3; ++step) Complete(step);
            int winner = Array.IndexOf(inputs, any.Result);
            Console.WriteLine($"join {order} {mode} {ready} {before} {Render(typed)} {Render(plain)} {winner} {Render(any.Unwrap())}");
        }
        TaskCompletionSource<int> number = new();
        TaskCompletionSource<string> text = new();
        Task mixed = Task.WhenAll(number.Task, text.Task, number.Task);
        text.SetException(new Exception("text"));
        Console.WriteLine($"mixed-partial {Flag(mixed.IsCompleted)}");
        number.SetException(new Exception("number"));
        Console.WriteLine($"mixed {Render(mixed)} {Render(Task.WhenAll(Array.Empty<Task>()))}");
    }

    static void Uncaptured()
    {
        var first = ExecutionContext.SuppressFlow();
        ExecutionContext.RestoreFlow();
        try { first.Undo(); }
        catch (InvalidOperationException) { Console.WriteLine("undo-restored rejected"); }
        var second = ExecutionContext.SuppressFlow();
        first.Undo();
        Console.WriteLine($"undo-again {Flag(ExecutionContext.IsFlowSuppressed())}");
        try { second.Undo(); }
        catch (InvalidOperationException) { Console.WriteLine("undo-stale rejected"); }

        using CancellationTokenSource cancel = new();
        AsyncLocal<int> local = new();
        string trace = "";
        local.Value = 1;
        cancel.Token.Register(() => { trace += local.Value; local.Value = 7; });
        local.Value = 2;
        cancel.Token.UnsafeRegister(_ => { trace += local.Value; local.Value = 6; }, null);
        local.Value = 3;
        cancel.Token.Register(() => { trace += local.Value; local.Value = 8; });
        local.Value = 4;
        cancel.Cancel();
        Console.WriteLine($"unsafe-order {trace} {local.Value}");
        cancel.Token.UnsafeRegister(_ => { trace += local.Value; local.Value = 9; }, null);
        Console.WriteLine($"unsafe-late {trace} {local.Value}");

        Pump pump = new();
        foreach (bool inline in new[] { false, true })
        {
            SynchronizationContext sync = new();
            SynchronizationContext.SetSynchronizationContext(sync);
            local.Value = 10;
            TaskCompletionSource<int> source = new();
            Task<int> child;
            using (ExecutionContext.SuppressFlow())
            {
                child = source.Task.ContinueWith(_ =>
                {
                    int seen = local.Value + 100 * Flag(SynchronizationContext.Current == sync);
                    local.Value = 42;
                    SynchronizationContext.SetSynchronizationContext(null);
                    return seen;
                }, default, inline ? TaskContinuationOptions.ExecuteSynchronously : TaskContinuationOptions.None, pump);
            }
            local.Value = 23;
            source.SetResult(1);
            _ = pump.Step();
            Console.WriteLine($"uncaptured {Flag(inline)} {child.Result} {local.Value} {Flag(SynchronizationContext.Current == null)}");
        }
    }

    static void Continuations()
    {
        Pump pump = new();
        AsyncLocal<int> local = new();
        int calls = 0;
        int Invoke(Task<int> parent)
        {
            ++calls;
            int value = local.Value;
            local.Value = 91;
            return value;
        }

        using CancellationTokenSource active = new();
        var conditions = new[]
        {
            TaskContinuationOptions.OnlyOnRanToCompletion, TaskContinuationOptions.OnlyOnFaulted,
            TaskContinuationOptions.OnlyOnCanceled, TaskContinuationOptions.NotOnRanToCompletion,
            TaskContinuationOptions.NotOnFaulted, TaskContinuationOptions.NotOnCanceled
        };
        foreach (var end in new[] { TaskStatus.RanToCompletion, TaskStatus.Faulted, TaskStatus.Canceled })
        {
            TaskCompletionSource<int> source = new();
            List<Task<int>> children = new();
            foreach (var condition in conditions)
            {
                ++local.Value;
                children.Add(source.Task.ContinueWith(Invoke, active.Token, condition, pump));
            }
            if (end == TaskStatus.RanToCompletion) source.SetResult(1);
            if (end == TaskStatus.Faulted) source.SetException(new Exception("parent"));
            if (end == TaskStatus.Canceled) source.SetCanceled();
            int before = children.Count(task => task.IsCanceled);
            while (pump.Step()) { }
            string Render(Task<int> child) => child.IsCanceled ? $"c{Matches(child, active.Token)}" : child.Result.ToString();
            Console.WriteLine($"filters {end} {before} {string.Join(",", children.Select(Render))} {calls} {local.Value}");
        }
        try
        {
            _ = Task.FromResult(1).ContinueWith(Invoke, active.Token,
                TaskContinuationOptions.NotOnRanToCompletion | TaskContinuationOptions.NotOnFaulted |
                TaskContinuationOptions.NotOnCanceled, pump);
        }
        catch (ArgumentOutOfRangeException) { Console.WriteLine("filters rejected"); }

        using CancellationTokenSource orphan = new();
        var unowned = new TaskCompletionSource<int>().Task.ContinueWith(Invoke, orphan.Token,
            TaskContinuationOptions.None, pump);
        orphan.Cancel();
        Console.WriteLine($"unowned {unowned.Status} {Flag(unowned.IsCanceled && Matches(unowned, orphan.Token) == 1)}");

        foreach (bool lazy in new[] { false, true })
        {
            for (int stage = 0; stage < 4; ++stage)
            {
                using CancellationTokenSource token = new();
                TaskCompletionSource<int> source = new();
                if (stage == 0) token.Cancel();
                var options = lazy ? TaskContinuationOptions.LazyCancellation : TaskContinuationOptions.None;
                Task<int> child = source.Task.ContinueWith(Invoke, token.Token, options, pump);
                if (stage == 1) token.Cancel();
                int before = Flag(child.IsCanceled);
                source.SetResult(1);
                if (stage == 2) token.Cancel();
                int scheduled = Flag(child.IsCanceled);
                _ = pump.Step();
                if (stage == 3) token.Cancel();
                int same = child.IsCanceled ? Matches(child, token.Token) : 0;
                Console.WriteLine($"cancel-child {Flag(lazy)} {stage} {before} {scheduled} {child.Status} {same} {calls}");
            }
        }

        using CancellationTokenSource running = new();
        var ready = Task.FromResult(1);
        Task<int> cooperative = ready.ContinueWith(_ =>
        {
            running.Cancel();
            running.Token.ThrowIfCancellationRequested();
            return 0;
        }, running.Token, TaskContinuationOptions.ExecuteSynchronously, pump);
        try { cooperative.GetAwaiter().GetResult(); }
        catch (OperationCanceledException ex)
        {
            Console.WriteLine($"cancel-running {cooperative.Status} {ex.GetType().Name} {Flag(ex.CancellationToken == running.Token)}");
        }
        using CancellationTokenSource ignored = new();
        Task<int> result = ready.ContinueWith(_ => { ignored.Cancel(); return 17; },
            ignored.Token, TaskContinuationOptions.ExecuteSynchronously, pump);
        Task<int> mismatch = ready.ContinueWith<int>(_ => throw new OperationCanceledException(ignored.Token),
            active.Token, TaskContinuationOptions.ExecuteSynchronously, pump);
        Task<int> dormant = ready.ContinueWith<int>(_ => throw new OperationCanceledException(active.Token),
            active.Token, TaskContinuationOptions.ExecuteSynchronously, pump);
        Console.WriteLine($"cancel-ignore {result.Result} {mismatch.Status} {dormant.Status}");
    }

    static void Notifications()
    {
        List<string> changes = new();
        void Record(string id, AsyncLocalValueChangedArgs<int> args) =>
            changes.Add($"{id}{args.PreviousValue}>{args.CurrentValue}/{Flag(args.ThreadContextChanged)}");
        void Flush(string label)
        {
            Console.WriteLine($"{label} {string.Join(",", changes)}");
            changes.Clear();
        }
        AsyncLocal<int> a = new(args => Record("a", args));
        AsyncLocal<int> b = new(args => Record("b", args));
        AsyncLocal<int> c = new(args => Record("c", args));
        var empty = ExecutionContext.Capture();
        a.Value = 0;
        a.Value = 3;
        a.Value = 3;
        b.Value = 4;
        var pair = ExecutionContext.Capture();
        Flush("notify-write");
        a.Value = 5;
        c.Value = 6;
        Flush("notify-add");
        try
        {
            ExecutionContext.Run(pair, _ =>
            {
                Flush("notify-enter");
                b.Value = 7;
                ExecutionContext.Run(empty, _ => Flush("notify-empty"), null);
                Flush("notify-reenter");
                throw new Exception("unwind");
            }, null);
        }
        catch (Exception ex) when (ex.Message == "unwind") { Flush("notify-exit"); }
        ExecutionContext.Run(ExecutionContext.Capture(), _ => { }, null);
        Console.WriteLine($"notify-identical {changes.Count} {a.Value} {b.Value} {c.Value}");
        object shared = new();
        AsyncLocal<object> reference = new(args =>
            changes.Add($"{Flag(args.PreviousValue == shared)}>{Flag(args.CurrentValue == shared)}/{Flag(args.ThreadContextChanged)}"));
        reference.Value = null;
        reference.Value = shared;
        reference.Value = shared;
        reference.Value = null;
        reference.Value = null;
        Flush("notify-ref");
        AsyncLocal<int> reentrant = null;
        reentrant = new(args =>
        {
            Record("r", args);
            if (!args.ThreadContextChanged && reentrant.Value == 8) reentrant.Value = 9;
            if (!args.ThreadContextChanged && args.CurrentValue == 10) throw new Exception("handler");
        });
        reentrant.Value = 8;
        Flush("notify-reentrant");
        try { reentrant.Value = 10; }
        catch (Exception ex) { Console.WriteLine($"notify-error {ex.Message} {reentrant.Value}"); }
        reentrant.Value = 11;
        Flush("notify-recover");
    }

    static void NotificationBoundaries()
    {
        List<string> changes = new();
        AsyncLocal<int> local = new(args =>
            changes.Add($"{args.PreviousValue}>{args.CurrentValue}/{Flag(args.ThreadContextChanged)}"));
        local.Value = 30;
        Workers pool;
        using (ExecutionContext.SuppressFlow()) pool = new Workers(1);
        Task<int> work;
        using (pool)
        {
            work = pool.Submit(_ =>
            {
                local.Value = 31;
                throw new Exception("worker");
            });
        }
        Console.WriteLine($"notify-worker {work.Status} {local.Value} {string.Join(",", changes)}");
        changes.Clear();
        using CancellationTokenSource source = new();
        source.Token.Register(() =>
        {
            local.Value = 33;
            throw new Exception("cancel");
        });
        local.Value = 32;
        try { source.Cancel(); }
        catch (AggregateException ex)
        {
            Console.WriteLine($"notify-cancel {ex.InnerException.Message} {local.Value} {string.Join(",", changes)}");
        }
    }

    static void Synchronization()
    {
        try { _ = TaskScheduler.FromCurrentSynchronizationContext(); }
        catch (InvalidOperationException) { Console.WriteLine("sync-missing rejected"); }
        ContextPump first = new(), other = new();
        AsyncLocal<int> value = new();
        value.Value = 12;
        SynchronizationContext.SetSynchronizationContext(first);
        var captured = ExecutionContext.Capture();
        SynchronizationContext.SetSynchronizationContext(other);
        value.Value = 13;
        try
        {
            ExecutionContext.Run(captured, _ =>
            {
                Console.WriteLine($"sync-enter {Flag(SynchronizationContext.Current == other)} {value.Value}");
                SynchronizationContext.SetSynchronizationContext(null);
                throw new Exception("restore");
            }, null);
        }
        catch (Exception ex) when (ex.Message == "restore")
        {
            Console.WriteLine($"sync-exit {Flag(SynchronizationContext.Current == other)} {value.Value}");
        }
        SynchronizationContext.SetSynchronizationContext(first);
        TaskScheduler scheduler = TaskScheduler.FromCurrentSynchronizationContext();
        TaskCompletionSource<int> source = new();
        Task<int> Register(bool inline, bool fail = false) =>
            source.Task.ContinueWith(parent =>
            {
                int result = parent.Result + value.Value + 100 * Flag(SynchronizationContext.Current == first);
                value.Value = 70;
                SynchronizationContext.SetSynchronizationContext(null);
                if (fail) throw new Exception("sync-body");
                return result;
            }, CancellationToken.None, inline ? TaskContinuationOptions.ExecuteSynchronously : TaskContinuationOptions.None,
               scheduler);
        var queued = Register(false);
        value.Value = 14;
        var same = Register(true);
        var failed = Register(false, true);
        value.Value = 15;
        source.SetResult(2);
        Console.WriteLine($"sync-inline {same.Result} {Flag(queued.IsCompleted)} {Flag(SynchronizationContext.Current == first)} {value.Value}");
        bool posted = first.Step();
        Console.WriteLine($"sync-post {Flag(posted)} {queued.Result} {Flag(failed.IsCompleted)} {value.Value}");
        first.Step();
        Console.WriteLine($"sync-fault {failed.Status} {failed.Exception.InnerException.Message} {Flag(SynchronizationContext.Current == first)} {value.Value}");

        TaskCompletionSource<int> foreign = new();
        var pending = foreign.Task.ContinueWith(parent =>
            value.Value + 100 * Flag(SynchronizationContext.Current == other),
            CancellationToken.None, TaskContinuationOptions.ExecuteSynchronously, scheduler);
        bool isolated = false;
        Thread producer = new(() =>
        {
            isolated = SynchronizationContext.Current == null;
            foreign.SetResult(0);
        });
        producer.Start();
        producer.Join();
        Console.WriteLine($"sync-cross {Flag(isolated)} {Flag(pending.IsCompleted)} {Flag(other.Step())}");
        SynchronizationContext.SetSynchronizationContext(other);
        value.Value = 16;
        first.Step();
        Console.WriteLine($"sync-pump {pending.Result} {value.Value} {Flag(SynchronizationContext.Current == other)} {Flag(first.Step())}");
        SynchronizationContext.SetSynchronizationContext(null);
    }

    static void Cancellation()
    {
        string trace = "";
        var none = CancellationToken.None;
        var inert = none.Register(() => trace += "x");
        Console.WriteLine($"none {Flag(none.CanBeCanceled)} {Flag(none.IsCancellationRequested)} {Flag(inert.Unregister())}");
        using CancellationTokenSource source = new();
        var token = source.Token;
        var removed = token.Register(() => trace += "x");
        var copy = removed;
        bool unregistered = removed.Unregister();
        Console.WriteLine($"unregister {Flag(unregistered)} {Flag(copy.Unregister())} {Flag(token.CanBeCanceled)}");
        token.Register(() => trace += "A");
        var skipped = token.Register(() => trace += "x");
        CancellationTokenRegistration self = default;
        self = token.Register(() =>
        {
            trace += $"B{Flag(token.IsCancellationRequested)}{Flag(skipped.Unregister())}";
            self.Dispose();
            source.Cancel();
            token.Register(() => trace += "C");
            trace += "D";
        });
        token.Register(() => trace += "E");
        source.Cancel();
        source.Cancel();
        Console.WriteLine($"notify {trace} {Flag(self.Unregister())}");
        var late = token.Register(() => trace += "L");
        Console.WriteLine($"late-register {trace} {Flag(late.Unregister())}");
        try { token.Register(() => throw new InvalidOperationException("late")); }
        catch (InvalidOperationException ex) { Console.WriteLine($"late-error {ex.Message}"); }
        try { token.ThrowIfCancellationRequested(); }
        catch (OperationCanceledException ex) { Console.WriteLine($"throw-token {Flag(ex.CancellationToken == token)}"); }

        foreach (bool first in new[] { false, true })
        {
            using CancellationTokenSource errors = new();
            trace = "";
            errors.Token.Register(() => { trace += "A"; throw new Exception("a"); });
            errors.Token.Register(() => trace += "B");
            errors.Token.Register(() => { trace += "C"; throw new Exception("c"); });
            string messages = "";
            try { errors.Cancel(first); }
            catch (AggregateException ex) { messages = string.Join(",", ex.InnerExceptions.Select(x => x.Message)); }
            catch (Exception ex) { messages = ex.Message; }
            errors.Cancel();
            Console.WriteLine($"callback-errors {Flag(first)} {trace} {messages}");
        }

        using CancellationTokenSource a = new();
        using CancellationTokenSource b = new();
        using var linked = CancellationTokenSource.CreateLinkedTokenSource(a.Token, b.Token, b.Token);
        using var nested = CancellationTokenSource.CreateLinkedTokenSource(linked.Token);
        TaskCompletionSource<int> task = new();
        int calls = 0;
        nested.Token.Register(() => { ++calls; task.TrySetCanceled(nested.Token); });
        b.Cancel();
        Console.WriteLine($"linked {Flag(a.IsCancellationRequested)} {Flag(linked.IsCancellationRequested)} {task.Task.Status} {calls}");
        a.Cancel();
        using var already = CancellationTokenSource.CreateLinkedTokenSource(a.Token, none);
        Console.WriteLine($"linked-late {Flag(already.IsCancellationRequested)} {calls}");

        using CancellationTokenSource parent = new();
        using var manual = CancellationTokenSource.CreateLinkedTokenSource(parent.Token);
        manual.Cancel();
        Console.WriteLine($"manual {Flag(manual.IsCancellationRequested)} {Flag(parent.IsCancellationRequested)}");
        var detached = CancellationTokenSource.CreateLinkedTokenSource(parent.Token);
        var saved = detached.Token;
        saved.Register(() => ++calls);
        detached.Dispose();
        detached.Dispose();
        parent.Cancel();
        saved.Register(() => ++calls);
        Console.WriteLine($"detached {Flag(saved.CanBeCanceled)} {Flag(saved.IsCancellationRequested)} {calls}");
        try { detached.Cancel(); }
        catch (ObjectDisposedException) { Console.WriteLine("disposed-cancel rejected"); }
        try { _ = detached.Token; }
        catch (ObjectDisposedException) { Console.WriteLine("disposed-token rejected"); }
        try { _ = CancellationTokenSource.CreateLinkedTokenSource(Array.Empty<CancellationToken>()); }
        catch (ArgumentException) { Console.WriteLine("empty-linked rejected"); }
        source.Dispose();
        token.Register(() => ++calls);
        Console.WriteLine($"disposed-requested {Flag(token.IsCancellationRequested)} {calls}");
    }

    static void Waiting()
    {
        using CancellationTokenSource a = new();
        using CancellationTokenSource b = new();
        using CancellationTokenSource pre = new();
        pre.Cancel();
        TaskCompletionSource<int> original = new();
        Task<int> src = original.Task;
        Console.WriteLine($"wait-none {Flag(src.WaitAsync(CancellationToken.None) == src)}");
        Task<int> early = src.WaitAsync(pre.Token);
        Console.WriteLine($"wait-early {early.Status} {Matches(early, pre.Token)} {Flag(src.IsCompleted)}");
        Task<int> left = src.WaitAsync(a.Token);
        Task<int> right = src.WaitAsync(b.Token);
        Console.WriteLine($"split {Flag(left != src)} {Flag(left != right)} {Flag(right.IsCompleted)}");
        a.Cancel();
        Console.WriteLine($"split-cancel {Matches(left, a.Token)} {Flag(right.IsCompleted)} {Flag(src.IsCompleted)}");
        original.SetResult(42);
        b.Cancel();
        Console.WriteLine($"split-finish {right.Result} {Matches(left, a.Token)} {src.Result}");
        Console.WriteLine($"done-first {Flag(src.WaitAsync(pre.Token) == src)} {src.WaitAsync(pre.Token).Result}");

        using CancellationTokenSource active = new();
        TaskCompletionSource<int> failed = new();
        Task<int> failedWait = failed.Task.WaitAsync(active.Token);
        failed.SetException(new Exception[] { new Exception("first"), new Exception("next") });
        Console.WriteLine($"wait-fault {failedWait.Status} {string.Join(",", failedWait.Exception.InnerExceptions.Select(e => e.Message))}");
        TaskCompletionSource<int> canceled = new();
        Task<int> canceledWait = canceled.Task.WaitAsync(active.Token);
        canceled.SetCanceled(b.Token);
        Console.WriteLine($"wait-parent {Matches(canceledWait, b.Token)} {Flag(active.IsCancellationRequested)}");
        try { Task.WhenAll(left, canceled.Task).GetAwaiter().GetResult(); }
        catch (TaskCanceledException ex) { Console.WriteLine($"all-token {Flag(ex.CancellationToken == a.Token)}"); }
        Console.WriteLine($"any-token {Matches(Task.WhenAny(canceled.Task, left).Unwrap(), b.Token)}");

        TaskCompletionSource<Task<int>> outer = new();
        TaskCompletionSource<int> inner = new();
        Task<int> proxy = outer.Task.Unwrap();
        Console.WriteLine($"unwrap-start {Flag(proxy.IsCompleted)}");
        outer.SetResult(inner.Task);
        Console.WriteLine($"unwrap-pending {Flag(proxy.IsCompleted)} {Flag(outer.Task.Unwrap() == inner.Task)}");
        inner.SetResult(33);
        Console.WriteLine($"unwrap-value {proxy.Result}");
        TaskCompletionSource<Task<int>> outerError = new();
        Task<int> fault = outerError.Task.Unwrap();
        outerError.SetException(new Exception[] { new Exception("a"), new Exception("b") });
        Console.WriteLine($"outer-fault {string.Join(",", fault.Exception.InnerExceptions.Select(e => e.Message))}");
        TaskCompletionSource<Task<int>> outerCancel = new();
        Task<int> stop = outerCancel.Task.Unwrap();
        outerCancel.SetCanceled(a.Token);
        Console.WriteLine($"outer-token {Matches(stop, a.Token)}");
        Pump pump = new();
        Task<int> queuedFault = src.ContinueWith(_ => failed.Task, pump).Unwrap();
        Task<int> queuedCancel = src.ContinueWith(_ => canceled.Task, pump).Unwrap();
        Console.WriteLine($"queued-unwrap {Flag(queuedFault.IsCompleted)} {Flag(queuedCancel.IsCompleted)}");
        if (!pump.Step()) throw new Exception("queued fault missing");
        Console.WriteLine($"inner-fault {string.Join(",", queuedFault.Exception.InnerExceptions.Select(e => e.Message))} {Flag(queuedCancel.IsCompleted)}");
        if (!pump.Step()) throw new Exception("queued cancellation missing");
        Console.WriteLine($"inner-token {Matches(queuedCancel, b.Token)}");
    }

    static void Scheduling()
    {
        using CancellationTokenSource pending = new();
        using CancellationTokenSource pre = new();
        using CancellationTokenSource running = new();
        using CancellationTokenSource ignored = new();
        using CancellationTokenSource untouched = new();
        using CancellationTokenSource foreign = new();
        pre.Cancel();
        using ManualResetEventSlim began = new();
        using ManualResetEventSlim resume = new();
        int calls = 0;
        string trace = "";
        Task<int> blocker, skipped, early, cooperative, returned, wrong, notRequested, failed, last;
        using (Workers single = new(1))
        {
            blocker = single.Submit(_ =>
            {
                trace += "A";
                began.Set();
                resume.Wait();
                return 1;
            });
            began.Wait();
            skipped = single.Submit(_ => ++calls, pending.Token);
            early = single.Submit(_ => ++calls, pre.Token);
            pending.Cancel();
            Console.WriteLine($"queued-cancel {Flag(skipped.IsCompleted)} {Flag(early.IsCompleted)} {calls}");
            cooperative = single.Submit(token =>
            {
                trace += "B";
                running.Cancel();
                token.ThrowIfCancellationRequested();
                return 2;
            }, running.Token);
            returned = single.Submit(_ => { trace += "C"; ignored.Cancel(); return 3; }, ignored.Token);
            wrong = single.Submit(_ =>
            {
                trace += "D";
                foreign.Cancel();
                throw new OperationCanceledException(pre.Token);
            }, foreign.Token);
            notRequested = single.Submit(token => throw new OperationCanceledException(token), untouched.Token);
            failed = single.Submit(_ => throw new InvalidOperationException("worker"));
            last = single.Submit(_ => { trace += "E"; return 5; });
            resume.Set();
        }
        Console.WriteLine($"drain {trace} {blocker.Result} {last.Result} {calls}");
        Console.WriteLine($"skip {skipped.Status} {early.Status}");
        static void ObserveCancellation(string name, Task task, CancellationToken token)
        {
            try { task.GetAwaiter().GetResult(); }
            catch (OperationCanceledException ex)
            {
                Console.WriteLine($"{name} {ex.GetType().Name} {Flag(ex.CancellationToken == token)}");
            }
        }
        ObserveCancellation("skipped-token", skipped, pending.Token);
        ObserveCancellation("cooperative", cooperative, running.Token);
        ObserveCancellation("combined-token", Task.WhenAll(cooperative, skipped), running.Token);
        ObserveCancellation("completion-token", Task.WhenAll(new Task[] { cooperative, skipped }), running.Token);
        Console.WriteLine($"ignored {returned.Status} {returned.Result}");
        Console.WriteLine($"mismatch {wrong.Status} {notRequested.Status}");
        Console.WriteLine($"worker-fault {failed.Status} {failed.Exception.InnerException.Message}");

        using CountdownEvent arrived = new(2);
        using ManualResetEventSlim left = new();
        using ManualResetEventSlim right = new();
        using Workers pair = new(2);
        var a = pair.Submit(_ => { arrived.Signal(); left.Wait(); return 17; });
        var b = pair.Submit(_ => { arrived.Signal(); right.Wait(); return 26; });
        var all = Task.WhenAll(a, b);
        var any = Task.WhenAny(a, b);
        arrived.Wait();
        Console.WriteLine($"parallel {Flag(a.IsCompleted)} {Flag(b.IsCompleted)}");
        right.Set();
        Console.WriteLine($"parallel-first {Flag(any.Result == b)} {Flag(all.IsCompleted)}");
        left.Set();
        Console.WriteLine($"parallel-all {string.Join(",", all.Result)}");
    }

    static void ContextFlow()
    {
        AsyncLocal<int> value = new();
        AsyncLocal<int> other = new();
        using Workers single = new(1);
        Console.WriteLine($"local-default {value.Value} {other.Value}");
        value.Value = 11;
        other.Value = 22;
        var saved = ExecutionContext.Capture();
        value.Value = 33;
        try
        {
            ExecutionContext.Run(saved, _ =>
            {
                Console.WriteLine($"local-snapshot {value.Value} {other.Value}");
                value.Value = 44;
                var inner = ExecutionContext.Capture();
                value.Value = 55;
                ExecutionContext.Run(inner, _ =>
                {
                    Console.WriteLine($"local-nested {value.Value}");
                    value.Value = 66;
                    other.Value = 77;
                }, null);
                Console.WriteLine($"local-back {value.Value} {other.Value}");
                throw new InvalidOperationException("unwind");
            }, null);
        }
        catch (InvalidOperationException ex) when (ex.Message == "unwind")
        {
            Console.WriteLine($"local-unwind {value.Value} {other.Value}");
        }
        ExecutionContext.Run(saved, _ => Console.WriteLine($"local-reuse {value.Value} {other.Value}"), null);
        using (ExecutionContext.SuppressFlow())
        {
            Console.WriteLine($"flow-off {Flag(ExecutionContext.IsFlowSuppressed())} {Flag(ExecutionContext.Capture() == null)} {value.Value}");
            try
            {
                using (ExecutionContext.SuppressFlow()) { }
                Console.WriteLine($"flow-nested {Flag(ExecutionContext.IsFlowSuppressed())}");
            }
            catch (InvalidOperationException) { Console.WriteLine("flow-nested rejected"); }
            ExecutionContext.Run(saved, _ =>
                Console.WriteLine($"flow-explicit {Flag(ExecutionContext.IsFlowSuppressed())} {value.Value}"), null);
            value.Value = 34;
            Console.WriteLine($"flow-still {Flag(ExecutionContext.IsFlowSuppressed())} {value.Value}");
        }
        Console.WriteLine($"flow-restored {Flag(ExecutionContext.IsFlowSuppressed())} {value.Value}");
        try { ExecutionContext.RestoreFlow(); }
        catch (InvalidOperationException) { Console.WriteLine("flow-invalid rejected"); }
        var control = ExecutionContext.SuppressFlow();
        bool rejected = false;
        Thread wrongThread = new(() =>
        {
            try { control.Undo(); }
            catch (InvalidOperationException) { rejected = true; }
        });
        wrongThread.Start();
        wrongThread.Join();
        Console.WriteLine($"flow-owner {Flag(rejected)} {Flag(ExecutionContext.IsFlowSuppressed())}");
        control.Undo();

        Pump pump = new();
        TaskCompletionSource<int> source = new();
        value.Value = 1;
        Task<int> inline = source.Task.ContinueWith(_ =>
        {
            int old = value.Value;
            value.Value = 101;
            return old;
        }, CancellationToken.None, TaskContinuationOptions.ExecuteSynchronously, pump);
        value.Value = 2;
        Task<int> queued = source.Task.ContinueWith(_ => value.Value, pump);
        Task<int> suppressed;
        using (ExecutionContext.SuppressFlow())
            suppressed = source.Task.ContinueWith(_ => value.Value, pump);
        value.Value = 91;
        source.SetResult(10);
        Console.WriteLine($"context-inline {inline.Result} {value.Value}");
        value.Value = 92;
        if (!pump.Step() || !pump.Step()) throw new InvalidOperationException();
        Console.WriteLine($"context-queued {queued.Result} {suppressed.Result} {value.Value}");

        using CancellationTokenSource cancel = new();
        int seen = -1;
        value.Value = 4;
        cancel.Token.Register(() => { seen = value.Value; value.Value = 104; });
        value.Value = 94;
        cancel.Cancel();
        Console.WriteLine($"context-callback {seen} {value.Value}");
        cancel.Token.Register(() => { seen = value.Value; value.Value = 105; });
        Console.WriteLine($"context-late {seen} {value.Value}");
        using CancellationTokenSource second = new();
        using (ExecutionContext.SuppressFlow())
            second.Token.Register(() => { seen = value.Value; value.Value = 106; });
        value.Value = 96;
        second.Cancel();
        Console.WriteLine($"context-no-capture {seen} {value.Value}");

        using ManualResetEventSlim release = new();
        Task<int> blocker = single.Submit(_ => { release.Wait(); return 0; });
        value.Value = 7;
        Task<int> before = single.Submit(_ => value.Value);
        Task<int> hidden;
        using (ExecutionContext.SuppressFlow())
            hidden = single.Submit(_ => value.Value + Flag(ExecutionContext.IsFlowSuppressed()) * 100);
        value.Value = 8;
        Task<int> failure = single.Submit(_ =>
        {
            value.Value = 108;
            throw new Exception("worker-context");
        });
        value.Value = 9;
        Task<int> child = null;
        Task<int> parent = single.Submit(_ =>
        {
            int old = value.Value;
            value.Value = 109;
            child = single.Submit(_ => value.Value);
            value.Value = 119;
            return old;
        });
        value.Value = 99;
        release.Set();
        blocker.GetAwaiter().GetResult();
        Console.WriteLine($"worker-capture {before.Result} {hidden.Result} {value.Value}");
        Console.WriteLine($"worker-restore {parent.Result} {child.Result} {failure.Status} {value.Value}");
    }
}
