using System;
using System.Threading;
using System.Threading.Tasks;

public static class Deferred
{
    static TaskCompletionSource<int> input;
    static TaskCompletionSource<int> alias;
    static TaskCompletionSource<int> second;
    static Task<int> result;
    static Task<int> copy;
    static ValueTask<int> value;
    static int progress;
    static int origin;

    sealed class Transform
    {
        readonly int offset;

        internal Transform(int n) { offset = n; }

        internal int Add(int n)
        {
            GC.Collect();
            progress += 7;
            return n + offset;
        }
    }

    static async Task<int> Compute(Task<int> gate, Func<int, int> apply)
    {
        progress += 1;
        try
        {
            int n = await gate;
            if (n == 0) throw new DivideByZeroException("callback");
            return apply(n);
        }
        finally
        {
            progress += 100;
        }
    }

    static async ValueTask<int> Read(TaskCompletionSource<int> gate)
    {
        progress += 10;
        try
        {
            int n = await gate.Task.ConfigureAwait(false);
            progress += 20;
            return n * 7 - 1;
        }
        finally
        {
            progress += 1000;
        }
    }

    public static int Begin(int x)
    {
        if (x == 0)
        {
            origin = Environment.CurrentManagedThreadId;
            progress = 0;
            input = new TaskCompletionSource<int>();
            alias = input;
            second = new TaskCompletionSource<int>();
            result = Compute(input.Task, new Transform(31).Add);
            copy = result;
            value = Read(second);
        }
        return progress ^ x;
    }

    public static int Poll(int x)
    {
        GC.Collect();
        var current = value;
        var unrelated = new TaskCompletionSource<int>();
        unrelated.SetResult(x);
        int flags = (result.IsCompleted ? 1 : 0) + (current.IsCompleted ? 2 : 0)
            + (alias.Task == input.Task ? 4 : 0) + (result == copy ? 8 : 0)
            + (unrelated.Task == result ? 16 : 0) + (unrelated.Task == alias.Task ? 32 : 0);
        return progress * 100 + flags + unrelated.Task.Result;
    }

    public static int Collect(int x)
    {
        GC.Collect();
        return progress + x;
    }

    public static int Publish(int x)
    {
        if (x == 0) alias.SetResult(13);
        if (x == 1) second.SetResult(13);
        return progress + x;
    }

    public static int Cancel(int x)
    {
        if (x == 0) input.SetCanceled();
        if (x == 1) second.SetCanceled();
        return progress + x;
    }

    public static int Fail(int x)
    {
        if (x == 0) input.SetException(new InvalidOperationException("gate"));
        if (x == 1) second.SetException(new InvalidOperationException("gate"));
        return progress + x;
    }

    public static int Zero(int x)
    {
        if (x == 0) input.SetResult(0);
        if (x == 1) second.SetResult(0);
        return progress + x;
    }

    public static int Retry(int x)
    {
        if (alias.TrySetResult(x)) return -11;
        if (input.TrySetCanceled()) return -12;
        if (input.TrySetException(new Exception())) return -13;
        return progress + (origin == Environment.CurrentManagedThreadId ? 500 : 0) + x;
    }

    public static int ReadTask(int x)
    {
        if (!copy.IsCompleted) return -7001;
        try
        {
            return copy.GetAwaiter().GetResult() + x;
        }
        catch (OperationCanceledException) { return (copy.IsCanceled ? 301 : -301) + x; }
        catch (InvalidOperationException ex) { return (copy.IsFaulted ? 401 : -401) + ex.Message.Length + x; }
        catch (DivideByZeroException ex) { return (copy.IsFaulted ? 501 : -501) + ex.Message.Length + x; }
    }

    public static int ReadValue(int x)
    {
        var current = value;
        if (!current.IsCompleted) return -7002;
        try
        {
            return current.GetAwaiter().GetResult() + x;
        }
        catch (OperationCanceledException) { return (current.IsCanceled ? 302 : -302) + x; }
        catch (InvalidOperationException ex) { return (current.IsFaulted ? 402 : -402) + ex.Message.Length + x; }
    }

    public static int Direct(int x) => value.IsCompleted ? value.GetAwaiter().GetResult() + x : x;

    public static int FinishOnly(int x)
    {
        if (x == 0) alias.SetResult(29);
        return progress + x;
    }

    public static int FinishOther(int x)
    {
        if (x == 0) second.SetResult(5);
        return progress + x;
    }

    public static int Release(int x)
    {
        input = null;
        alias = null;
        second = null;
        result = null;
        copy = null;
        value = new ValueTask<int>(x);
        GC.Collect();
        var current = value;
        return current.Result;
    }

    static int inputId;
    static int outputId;
    static int next;
    [ThreadStatic] static TaskCompletionSource<int> perThread;

    static async Task<int> Chain(TaskCompletionSource<int> left, TaskCompletionSource<int> right)
    {
        int first = await left.Task;
        next += 30;
        int secondResult = await right.Task.ConfigureAwait(false);
        next += 50;
        return first * 100 + secondResult;
    }

    static async Task<int> Twice(Task<int> parent)
    {
        int n = await parent;
        next += 70;
        return n * 2;
    }

    public static int StartChain(int x)
    {
        if (x == 0)
        {
            next = 9;
            input = new TaskCompletionSource<int>();
            second = new TaskCompletionSource<int>();
            result = Chain(input, second);
            copy = Twice(result);
            inputId = input.Task.Id;
            outputId = result.Id;
        }
        return next + x;
    }

    public static int Advance(int x)
    {
        if (x == 0) input.SetResult(7);
        if (x == -1) second.SetResult(33);
        GC.Collect();
        int same = inputId == input.Task.Id && outputId == result.Id ? 1000 : 0;
        return same + next + (result.IsCompleted ? 1 : 0) + (copy.IsCompleted ? 2 : 0) + x;
    }

    public static int InspectChain(int x)
    {
        if (!result.IsCompleted || !copy.IsCompleted) return -10003;
        return result.Result ^ (copy.GetAwaiter().GetResult() + x);
    }

    public static int Control(int x)
    {
        var fresh = new TaskCompletionSource<int>();
        fresh.SetResult(x);
        return fresh.Task.Result + 17;
    }

    // This control script runs only on the NovaCLR hosts. Each case below
    // must refuse on its own operation without waiting on a host thread.
    public static int BlockTask(int x) => result.GetAwaiter().GetResult() ^ x;

    public static int CompleteAndBlock(int x)
    {
        FinishOnly(x);
        return second.Task.GetAwaiter().GetResult();
    }

    public static int BlockValue(int x)
    {
        var current = value;
        return current.GetAwaiter().GetResult() ^ x;
    }

    public static int Drop(int x)
    {
        var lost = new TaskCompletionSource<int>();
        var task = Twice(lost.Task);
        return task.IsCompleted ? 1 : x;
    }

    public static int LoseSource(int x)
    {
        var lost = new TaskCompletionSource<int>();
        result = lost.Task;
        return result.IsCompleted ? 1 : x;
    }

    public static int ForbiddenThread(int x)
    {
        perThread = new TaskCompletionSource<int>();
        return perThread.Task.IsCompleted ? 1 : x;
    }

    public static int Flowing(int x)
    {
        var local = new AsyncLocal<int>();
        local.Value = x + 17;
        input = new TaskCompletionSource<int>();
        result = Twice(input.Task);
        return result.IsCompleted ? 1 : local.Value;
    }
}
