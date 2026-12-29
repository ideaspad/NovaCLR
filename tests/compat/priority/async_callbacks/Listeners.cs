using System;
using System.Threading;
using System.Threading.Tasks;

public sealed class Target
{
    public int Total;
    public Target(int seed) => Total = seed;

    public int Add(int x)
    {
        Total = unchecked(Total * 23 + x);
        GC.Collect();
        return Total;
    }

    public void Append(int x) => Total = unchecked(Total * 13 + x);
}

public static class Listeners
{
    private static int visits;

    private static int Begin(int x)
    {
        visits = unchecked(visits * 7 + 1);
        GC.Collect();
        return unchecked(x + 11);
    }

    private static int Fail(int x)
    {
        visits = unchecked(visits * 7 + 2);
        throw new InvalidOperationException();
    }

    private static int End(int x)
    {
        visits = unchecked(visits * 7 + 3);
        return unchecked(19 * x + 5);
    }

    private static int Cancel(int x)
    {
        visits = unchecked(visits * 7 + 4);
        throw new TaskCanceledException();
    }

    private static void Stop(int x)
    {
        visits = unchecked(visits * 7 + 5);
        throw new ArgumentException();
    }

    private static Func<int, int> Broken()
        => new Func<int, int>(Begin) + new Func<int, int>(Fail) + new Func<int, int>(End);

    private static async Task<int> Plain(Task<int> source)
        => unchecked(17 + await source);

    private static async Task<int> Run(Task<int> source, Func<int, int> action)
    {
        int x = await source;
        return action(x);
    }

    private static async ValueTask<int> RunValue(Func<int, int> action, Task<int> source)
    {
        int x = await source.ConfigureAwait(false);
        return action(x);
    }

    private static async Task<int> Catch(Task<int> source, Func<int, int> action)
    {
        int x = await source;
        try { return action(x); }
        catch (InvalidOperationException)
        {
            int before = visits;
            GC.Collect();
            var good = action - new Func<int, int>(Fail);
            return unchecked(before * 17 + good(x));
        }
        finally { visits = unchecked(visits * 7 + 6); }
    }

    private static async ValueTask<int> CatchValue(Task<int> source, Func<int, int> action)
    {
        int x = await source;
        try { return action(x); }
        catch (InvalidOperationException)
        {
            int before = visits;
            GC.Collect();
            var good = action - new Func<int, int>(Fail);
            return unchecked(before * 23 + good(x));
        }
        finally { visits = unchecked(visits * 7 + 6); }
    }

    private static async Task<int> Notify(Task<int> source, Action<int> action)
    {
        int x = await source;
        try { action(x); }
        catch (ArgumentException)
        {
            GC.Collect();
            (action - new Action<int>(Stop))(~x);
            return 31;
        }
        return 11;
    }

    private static async ValueTask<int> Spilled(Task<int> source)
    {
        var callback = new Func<int, int>(new Target(37).Add) + new Func<int, int>(End);
        int value = await source;
        GC.Collect();
        return unchecked(callback(value) + ((Target)callback.GetInvocationList()[0].Target).Total);
    }

    private static async Task<int> Immediate(Func<int, int> action, int x)
        => action(await Task.FromResult(x));

    private static async Task<int> Carry(Func<int, int> action, Task<int> source)
    {
        var local = new AsyncLocal<int>();
        local.Value = 17;
        int x = await source;
        GC.Collect();
        return unchecked(action(x) * 7 + local.Value);
    }

    private static async Task<int> Outer(Task<int> source, Func<int, int> action)
    {
        try { return await RunValue(action, source); }
        catch (InvalidOperationException)
        {
            GC.Collect();
            return await Run(source, action - new Func<int, int>(Fail));
        }
    }

    public static int Control(int x)
    {
        var gate = new TaskCompletionSource<int>();
        var task = Plain(gate.Task);
        if (task.IsCompleted) return -701;
        gate.SetResult(x);
        return task.GetAwaiter().GetResult();
    }

    public static int Suspended(int x)
    {
        visits = 0;
        var gate = new TaskCompletionSource<int>();
        var task = Run(gate.Task, new Func<int, int>(Begin) + new Func<int, int>(new Target(17).Add));
        if (task.IsCompleted || visits != 0) return -702;
        GC.Collect();
        gate.SetResult(x);
        return unchecked(task.GetAwaiter().GetResult() * 13 + visits);
    }

    public static int SuspendedValue(int x)
    {
        visits = 0;
        var gate = new TaskCompletionSource<int>();
        var task = RunValue(new Func<int, int>(Begin) + new Func<int, int>(new Target(23).Add), gate.Task);
        if (task.IsCompleted || visits != 0) return -703;
        GC.Collect();
        gate.SetResult(x);
        return unchecked(task.GetAwaiter().GetResult() * 11 + visits);
    }

    public static int Synchronous(int x)
    {
        visits = 0;
        var task = Immediate(new Func<int, int>(Begin) + new Func<int, int>(End), x);
        if (!task.IsCompletedSuccessfully) return -704;
        return unchecked(task.GetAwaiter().GetResult() * 19 + visits);
    }

    public static int Inside(int x)
    {
        visits = 0;
        var gate = new TaskCompletionSource<int>();
        var task = Catch(gate.Task, Broken());
        if (task.IsCompleted || visits != 0) return -705;
        GC.Collect();
        gate.SetResult(x);
        return unchecked(task.GetAwaiter().GetResult() * 29 + visits);
    }

    public static int InsideValue(int x)
    {
        visits = 0;
        var gate = new TaskCompletionSource<int>();
        var task = CatchValue(gate.Task, Broken());
        if (task.IsCompleted || visits != 0) return -706;
        GC.Collect();
        gate.SetResult(x);
        return unchecked(task.GetAwaiter().GetResult() * 31 + visits);
    }

    public static int Outside(int x)
    {
        visits = 0;
        var gate = new TaskCompletionSource<int>();
        var task = Run(gate.Task, Broken());
        GC.Collect();
        gate.SetResult(x);
        if (!task.IsFaulted) return -707;
        try { return task.GetAwaiter().GetResult(); }
        catch (InvalidOperationException)
        {
            int before = visits;
            GC.Collect();
            var retry = Run(gate.Task, new Func<int, int>(End));
            return unchecked(before * 17 + retry.GetAwaiter().GetResult() * 23 + visits);
        }
    }

    public static int OutsideValue(int x)
    {
        visits = 0;
        var gate = new TaskCompletionSource<int>();
        var task = RunValue(Broken(), gate.Task).AsTask();
        GC.Collect();
        gate.SetResult(x);
        if (!task.IsFaulted) return -708;
        try { return task.GetAwaiter().GetResult(); }
        catch (InvalidOperationException)
        {
            int before = visits;
            GC.Collect();
            var retry = RunValue(new Func<int, int>(End), gate.Task);
            return unchecked(before * 19 + retry.GetAwaiter().GetResult() * 29 + visits);
        }
    }

    public static int VoidListener(int x)
    {
        visits = 0;
        var target = new Target(5);
        var gate = new TaskCompletionSource<int>();
        var task = Notify(gate.Task, new Action<int>(target.Append) + new Action<int>(Stop)
                                     + new Action<int>(target.Append));
        GC.Collect();
        gate.SetResult(x);
        return unchecked(task.GetAwaiter().GetResult() * 13 + target.Total * 31 + visits);
    }

    public static int Canceled(int x)
    {
        visits = 0;
        var gate = new TaskCompletionSource<int>();
        var task = Run(gate.Task, new Func<int, int>(Cancel) + new Func<int, int>(End));
        gate.SetResult(x);
        try { return task.GetAwaiter().GetResult(); }
        catch (OperationCanceledException)
        {
            return task.IsCanceled ? unchecked(x * 13 + visits) : -709;
        }
    }

    public static int InputFault(int x)
    {
        visits = 0;
        var gate = new TaskCompletionSource<int>();
        var task = Run(gate.Task, Broken());
        var error = new ArgumentException();
        gate.SetException(error);
        GC.Collect();
        try { return task.GetAwaiter().GetResult(); }
        catch (ArgumentException e)
        {
            return task.IsFaulted && e == error && visits == 0 ? x ^ 19 : -710;
        }
    }

    public static int NullListener(int x)
    {
        visits = 0;
        var gate = new TaskCompletionSource<int>();
        var task = RunValue(null, gate.Task);
        gate.SetResult(x);
        try { return task.GetAwaiter().GetResult(); }
        catch (NullReferenceException)
        {
            return Run(gate.Task, new Func<int, int>(Begin)).GetAwaiter().GetResult() ^ visits;
        }
    }

    public static int PrivateSpill(int x)
    {
        visits = 0;
        var gate = new TaskCompletionSource<int>();
        var task = Spilled(gate.Task);
        GC.Collect();
        gate.SetResult(x);
        return unchecked(task.GetAwaiter().GetResult() * 7 + visits);
    }

    public static int Interleave(int x)
    {
        visits = 0;
        var first = new TaskCompletionSource<int>();
        var second = new TaskCompletionSource<int>();
        var a = Run(first.Task, new Func<int, int>(new Target(41).Add));
        var b = Run(second.Task, Broken());
        GC.Collect();
        second.SetResult(~x);
        if (!b.IsFaulted || a.IsCompleted) return -711;
        try { return b.GetAwaiter().GetResult(); }
        catch (InvalidOperationException) { GC.Collect(); }
        first.SetResult(x);
        return unchecked(a.GetAwaiter().GetResult() * 11 + visits);
    }

    public static int Ambient(int x)
    {
        visits = 0;
        var gate = new TaskCompletionSource<int>();
        var task = Carry(new Func<int, int>(new Target(59).Add), gate.Task);
        GC.Collect();
        gate.SetResult(x);
        return task.GetAwaiter().GetResult();
    }

    public static int Nested(int x)
    {
        visits = 0;
        var gate = new TaskCompletionSource<int>();
        var task = Outer(gate.Task, Broken());
        GC.Collect();
        gate.SetResult(x);
        return unchecked(task.GetAwaiter().GetResult() * 13 + visits);
    }

    private static Func<int, int> Capture(int seed)
    {
        int total = seed;
        return x =>
        {
            GC.Collect();
            total = unchecked(total * 31 + x);
            return total;
        };
    }

    public static int Closure(int x)
    {
        var gate = new TaskCompletionSource<int>();
        var task = RunValue(Capture(41), gate.Task);
        GC.Collect();
        gate.SetResult(x);
        return task.GetAwaiter().GetResult();
    }

    private static async Task<int> Pair(Func<int, int> action, Action<int> report)
    {
        int x = await Task.FromResult(13);
        report(x);
        return action(x);
    }

    public static int TwoDelegates(int x)
    {
        var first = new Target(x);
        var task = Pair(new Func<int, int>(new Target(3).Add), new Action<int>(first.Append));
        return unchecked(task.GetAwaiter().GetResult() * 23 + first.Total);
    }

    private static object Missing(int x) => null;

    private static async ValueTask<int> ObjectCallback(Task<int> source, Func<int, object> action)
    {
        int x = await source;
        return action(x) == null ? x ^ 0x2d : -712;
    }

    public static int DifferentResult(int x)
    {
        var gate = new TaskCompletionSource<int>();
        var task = ObjectCallback(gate.Task, new Func<int, object>(Missing));
        GC.Collect();
        gate.SetResult(x);
        return task.GetAwaiter().GetResult();
    }

    // The reference may drop these uncompleted asynchronous operations. The
    // embedded runtime must reject them before leaving the host invocation.
    public static int AbandonTask(int x)
    {
        var gate = new TaskCompletionSource<int>();
        var task = Run(gate.Task, Broken());
        GC.Collect();
        return task.IsCompleted ? x : ~x;
    }

    public static int AbandonValue(int x)
    {
        var gate = new TaskCompletionSource<int>();
        var task = RunValue(new Func<int, int>(new Target(61).Add), gate.Task);
        GC.Collect();
        return task.IsCompleted ? x : ~x;
    }

    public static int Recovery(int x)
    {
        visits = 0;
        return unchecked(Run(Task.FromResult(x), new Func<int, int>(End)).GetAwaiter().GetResult() ^ visits);
    }
}
