using System;
using System.IO;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Threading;
using System.Threading.Tasks;

public static class FlowCases
{
    private static async Task<int> Resume(Task<int> source)
    {
        var local = new AsyncLocal<int>();
        local.Value = 51;
        ExecutionContext.SuppressFlow();
        int x = await source.ConfigureAwait(false);
        int value = local.Value;
        local.Value = x ^ 17;
        SynchronizationContext.SetSynchronizationContext(new SynchronizationContext());
        if (x < 0) throw new InvalidOperationException();
        return value + (ExecutionContext.IsFlowSuppressed() ? 1 : 2);
    }

    private static int ResumeCore(int x, bool deferred)
    {
        var owner = new AsyncLocal<int>();
        owner.Value = x + 5;
        var before = ExecutionContext.Capture();
        var source = new TaskCompletionSource<int>(deferred ? TaskCreationOptions.RunContinuationsAsynchronously : 0);
        var task = Resume(source.Task);
        if (before != ExecutionContext.Capture()) return -4;
        int result;
        try
        {
            source.SetResult(x);
            try { result = task.GetAwaiter().GetResult(); }
            catch (InvalidOperationException) { result = 11; }
            result += ExecutionContext.Capture() == before ? 100 : 200;
            result += SynchronizationContext.Current == null ? 1000 : 2000;
            return unchecked(result ^ owner.Value);
        }
        finally
        {
            SynchronizationContext.SetSynchronizationContext(null);
            ExecutionContext.Restore(before);
        }
    }

    public static int ResumeInline(int x) => ResumeCore(x, false);
    public static int ResumeQueued(int x) => ResumeCore(x, true);

    private sealed class Plain
    {
        public int Count;
        public void Change(object _)
        {
            Count++;
            var a = new AsyncLocal<int>();
            a.Value = 87;
            ExecutionContext.SuppressFlow();
            SynchronizationContext.SetSynchronizationContext(null);
            throw new InvalidOperationException();
        }

        public int Enter()
        {
            var a = new AsyncLocal<int>();
            a.Value = 27;
            var captured = ExecutionContext.Capture();
            var sync = new SynchronizationContext();
            SynchronizationContext.SetSynchronizationContext(sync);
            a.Value = 97;
            var current = ExecutionContext.Capture();
            var control = ExecutionContext.SuppressFlow();
            try
            {
                try { ExecutionContext.Run(captured, Change, null); }
                catch (InvalidOperationException)
                {
                    if (!ExecutionContext.IsFlowSuppressed() || SynchronizationContext.Current != sync) return -5;
                }
            }
            finally { control.Undo(); }
            return a.Value + Count + (ExecutionContext.Capture() == current ? 100 : 200);
        }
    }

    public static int RunThrow(int x)
    {
        var before = ExecutionContext.Capture();
        int value = Task.Run(new Plain().Enter).GetAwaiter().GetResult();
        if (ExecutionContext.Capture() != before || SynchronizationContext.Current != null) return -17;
        return value ^ x;
    }

    private sealed class Worker
    {
        public AsyncLocal<int> Local;
        public ExecutionContext Saved;
        public TaskCompletionSource<int> Done;
        public int Count;

        public int Read()
        {
            Count++;
            var value = Local.Value;
            int same = Saved == ExecutionContext.Capture() ? 1 : 2;
            Local.Value = value + 59;
            GC.Collect();
            return unchecked(31 * value + same + (ExecutionContext.IsFlowSuppressed() ? 100 : 200));
        }

        public int Fault()
        {
            Read();
            throw new InvalidOperationException();
        }

        public int Then(Task<int> source) => unchecked(source.Result + Read());

        public void Visit() => Done.SetResult(Read());

        public void Run(object state)
        {
            if (Read() < 0) throw new InvalidOperationException();
        }

        public int Nested()
        {
            int first = Local.Value;
            Local.Value ^= 23;
            int second = Task.Run(Read).GetAwaiter().GetResult();
            return unchecked(first + second * 11 + Local.Value);
        }
    }

    private static int Work(int x, int mode)
    {
        var local = new AsyncLocal<int>();
        local.Value = x;
        var worker = new Worker { Local = local, Saved = ExecutionContext.Capture() };
        var control = mode >= 3 ? ExecutionContext.SuppressFlow() : default;
        Task<int> task;
        try
        {
            if (mode == 0 || mode == 3) task = Task.Run(worker.Read);
            else if (mode == 2 || mode == 5) task = new Task<int>(worker.Fault);
            else if (mode == 6) task = Task.Run(worker.Nested);
            else task = new Task<int>(worker.Read);
        }
        finally { control.Undo(); }
        local.Value = x ^ 47;
        GC.Collect();
        if (mode != 0 && mode != 3 && mode != 6) task.RunSynchronously();
        int result;
        try { result = task.GetAwaiter().GetResult(); }
        catch (InvalidOperationException) { result = 37; }
        return unchecked(result + worker.Count * 19 + local.Value * 127);
    }

    public static int Queued(int x) => Work(x, 0);
    public static int Cold(int x) => Work(x, 1);
    public static int Fault(int x) => Work(x, 2);
    public static int NoFlowQueue(int x) => Work(x, 3);
    public static int NoFlowInline(int x) => Work(x, 4);
    public static int NoFlowFault(int x) => Work(x, 5);
    public static int NestedQueue(int x) => Work(x, 6);

    private static int Observe(int x, int mode)
    {
        var a = new AsyncLocal<int>();
        a.Value = x ^ 19;
        var source = new TaskCompletionSource<int>();
        var done = new TaskCompletionSource<int>();
        var worker = new Worker { Local = a, Saved = ExecutionContext.Capture(), Done = done };
        Task<int> result;
        var control = mode == 3 ? ExecutionContext.SuppressFlow() : default;
        try
        {
            if (mode < 2)
            {
                if (mode == 0) source.Task.GetAwaiter().OnCompleted(worker.Visit);
                else source.Task.GetAwaiter().UnsafeOnCompleted(worker.Visit);
                result = done.Task;
            }
            else result = source.Task.ContinueWith(worker.Then, TaskContinuationOptions.ExecuteSynchronously);
        }
        finally { control.Undo(); }
        a.Value = x + 71;
        GC.Collect();
        source.SetResult(x);
        return unchecked(result.GetAwaiter().GetResult() + worker.Count * 17 + a.Value * 29);
    }

    public static int Safe(int x) => Observe(x, 0);
    public static int Unsafe(int x) => Observe(x, 1);
    public static int Continue(int x) => Observe(x, 2);
    public static int ContinueSuppressed(int x) => Observe(x, 3);

    public static int RestoreWorker(int x)
    {
        var local = new AsyncLocal<int>();
        local.Value = x;
        var worker = new Worker { Local = local, Saved = ExecutionContext.Capture() };
        local.Value = x ^ 13;
        var expected = ExecutionContext.Capture();
        int value = 0;
        try { ExecutionContext.Run(worker.Saved, worker.Run, null); }
        catch (InvalidOperationException) { value = 5; }
        if (expected != ExecutionContext.Capture()) return -71;
        worker.Saved = null;
        if (worker.Saved != null) return -81;
        return unchecked(local.Value + worker.Count * 29 + value);
    }

    private static async Task<int> Inner(AsyncLocal<int> local, Task<int> source)
    {
        local.Value += 7;
        int input = await source.ConfigureAwait(false);
        GC.Collect();
        int result = local.Value;
        local.Value += 17;
        if (input < 0) throw new InvalidOperationException();
        return unchecked(result ^ input);
    }

    private static async Task<int> Outer(AsyncLocal<int> local, Task<int> source)
    {
        local.Value += 29;
        int result;
        try { result = await Inner(local, source); }
        catch (InvalidOperationException) { result = -17; }
        int outer = local.Value;
        local.Value ^= 83;
        return unchecked(result + outer * 37);
    }

    private static int NestedCore(int x, bool suppressed, bool deferred)
    {
        var local = new AsyncLocal<int>();
        local.Value = x;
        var source = new TaskCompletionSource<int>(deferred ? TaskCreationOptions.RunContinuationsAsynchronously : 0);
        var control = suppressed ? ExecutionContext.SuppressFlow() : default;
        Task<int> task;
        try { task = Outer(local, source.Task); }
        finally { control.Undo(); }
        if (local.Value != x || task.IsCompleted) return -44;
        local.Value = x ^ 43;
        GC.Collect();
        source.SetResult(x);
        return unchecked(task.GetAwaiter().GetResult() + local.Value * 101);
    }

    public static int Nested(int x) => NestedCore(x, false, false);
    public static int FlowOff(int x) => NestedCore(x, true, false);
    public static int FlowOffDeferred(int x) => NestedCore(x, true, true);

    private static async Task<int> Borrow(AsyncLocal<int> local, Task<int> child)
    {
        ExecutionContext.SuppressFlow();
        int value = await child;
        int atCompletion = local.Value;
        local.Value ^= 107;
        return unchecked(53 * atCompletion + value);
    }

    public static int IsolatedInner(int x)
    {
        var local = new AsyncLocal<int>();
        local.Value = x;
        var source = new TaskCompletionSource<int>();
        var inner = Inner(local, source.Task);
        var outer = Borrow(local, inner);
        local.Value = x ^ 61;
        var before = ExecutionContext.Capture();
        source.SetResult(x & int.MaxValue);
        int result = outer.GetAwaiter().GetResult();
        if (before != ExecutionContext.Capture()) return -506;
        return unchecked(29 * local.Value + result);
    }

    public static int Closure(int x)
    {
        var local = new AsyncLocal<int>();
        local.Value = x + 3;
        var saved = ExecutionContext.Capture();
        var task = Task.Run(() =>
        {
            GC.Collect();
            int result = local.Value;
            if (saved != ExecutionContext.Capture()) return -86;
            local.Value += 17;
            return result;
        });
        local.Value = x ^ 21;
        return unchecked(task.GetAwaiter().GetResult() + 79 * local.Value);
    }

    public static int CancelCallback(int x)
    {
        var local = new AsyncLocal<int>();
        local.Value = x;
        var done = new TaskCompletionSource<int>();
        var worker = new Worker { Local = local, Saved = ExecutionContext.Capture(), Done = done };
        var source = new CancellationTokenSource();
        var control = x < 0 ? ExecutionContext.SuppressFlow() : default;
        try { source.Token.Register(worker.Visit); }
        finally { control.Undo(); }
        local.Value ^= 59;
        GC.Collect();
        source.Cancel();
        return unchecked(done.Task.Result + 31 * local.Value);
    }

    private static async Task<int> Replay(Task<int> source, ExecutionContext saved)
    {
        int result = await source;
        if (saved == ExecutionContext.Capture()) return -84;
        ExecutionContext.Restore(saved);
        GC.Collect();
        return saved == ExecutionContext.Capture() ? result : ~result;
    }

    public static int PassContext(int x)
    {
        var local = new AsyncLocal<int>();
        local.Value = x;
        var first = ExecutionContext.Capture();
        local.Value ^= 73;
        var second = ExecutionContext.Capture();
        var input = new TaskCompletionSource<int>();
        var result = Replay(input.Task, first);
        input.SetResult(x + 11);
        if (ExecutionContext.Capture() != second) return -87;
        return unchecked(result.GetAwaiter().GetResult() + local.Value * 7);
    }

    private static async Task<int> DelayRead(AsyncLocal<int> local, int x)
    {
        int before = local.Value;
        local.Value = x + 7;
        await Task.Yield();
        return unchecked(31 * before + local.Value);
    }

    public static int Wrapped(int x)
    {
        var a = new AsyncLocal<int>();
        a.Value = x + 17;
        var task = Task.Run(() => DelayRead(a, x));
        a.Value = x + 21;
        GC.Collect();
        return unchecked(task.GetAwaiter().GetResult() + a.Value * 19);
    }

    public static int RestoreIdentity(int x)
    {
        var local = new AsyncLocal<int>();
        if (x != 0) local.Value = x;
        var before = ExecutionContext.Capture();
        var outer = ExecutionContext.SuppressFlow();
        var inner = ExecutionContext.SuppressFlow();
        inner.Undo();
        if (!ExecutionContext.IsFlowSuppressed()) return -17;
        if (ExecutionContext.Capture() != null) return -18;
        if (x < 0) ExecutionContext.RestoreFlow();
        else outer.Undo();
        return unchecked(local.Value + (before == ExecutionContext.Capture() ? 11 : 19));
    }

    public static int Recovery(int x) => ExecutionContext.IsFlowSuppressed() || SynchronizationContext.Current != null ? ~x : x;
}

public static class Reference
{
    public static void Main()
    {
        using var records = new StreamWriter("machines.tsv");
        foreach (var method in typeof(FlowCases).GetMethods(BindingFlags.NonPublic | BindingFlags.Static))
        {
            var machine = method.GetCustomAttribute<AsyncStateMachineAttribute>()?.StateMachineType;
            if (machine == null) continue;
            var body = machine.GetMethod("MoveNext", BindingFlags.Instance | BindingFlags.NonPublic);
            records.WriteLine($"{method.Name}\t{machine.FullName}::MoveNext\t{body.MetadataToken:X8}");
        }
        foreach (var method in typeof(FlowCases).GetMethods(BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly))
        {
            var entry = method.CreateDelegate<Func<int, int>>();
            Console.Write("FlowCases\t" + method.Name);
            foreach (int x in new[] {0, 1, -1, int.MinValue, int.MaxValue})
            {
                var context = ExecutionContext.Capture();
                try { Console.Write("\t" + entry(x)); }
                finally { ExecutionContext.Restore(context); }
            }
            Console.WriteLine();
        }
    }
}
