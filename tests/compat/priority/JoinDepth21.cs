using System;
using System.Threading.Tasks;

// Non-generic task inputs and completion sources, consumed by real
// Task and Task<int> state machines with different builder layouts.
public static class PlainJoinCases
{
    private static async Task<int> All(Task left, Task right)
    {
        await Task.WhenAll(new Task[] { right, left, right });
        return 31;
    }

    private static async Task<int> Any(Task left, Task right)
    {
        Task winner = await Task.WhenAny(left, right);
        return winner == left ? 41 : 17;
    }

    private static async Task<int> Direct(Task source)
    {
        await source;
        return 71;
    }

    private static async Task Relay(Task source)
    {
        await source;
    }

    private static async Task WaitBoth(Task left, Task right)
    {
        await Task.WhenAll(new Task[] { left, right });
    }

    public static int RelayChain(int x)
    {
        var source = new TaskCompletionSource();
        Task current = source.Task;
        for (int i = 0; i < 256; ++i)
            current = Relay(current);
        if (current.IsCompleted) return -27;
        var next = Direct(current);
        if (!source.TrySetResult() || source.TrySetResult()) return -71;
        return unchecked(next.GetAwaiter().GetResult() - x);
    }

    public static int RelayCompleted(int x)
    {
        var completed = Relay(Task.CompletedTask);
        completed.GetAwaiter().GetResult();
        return completed == Task.CompletedTask ? x ^ 13 : -9;
    }

    public static int RelayError(int x)
    {
        var source = new TaskCompletionSource();
        var cause = new ArgumentException();
        Task result = WaitBoth(Relay(source.Task), Task.CompletedTask);
        source.SetException(cause);
        try { result.GetAwaiter().GetResult(); }
        catch (ArgumentException error) { return error == cause ? x ^ 83 : -10; }
        return -99;
    }

    public static int RelayCancel(int x)
    {
        var source = new TaskCompletionSource();
        var result = WaitBoth(Task.CompletedTask, source.Task);
        source.SetCanceled();
        try { result.GetAwaiter().GetResult(); }
        catch (TaskCanceledException) { return result.IsCanceled ? x ^ 107 : -27; }
        return -126;
    }

    public static int One(int x)
    {
        var input = new TaskCompletionSource();
        var result = Direct(input.Task);
        if (result.IsCompleted) return -41;
        input.SetResult();
        return unchecked(result.GetAwaiter().GetResult() + x);
    }

    public static int Two(int x)
    {
        var first = new TaskCompletionSource();
        var second = new TaskCompletionSource();
        var all = All(first.Task, second.Task);
        var race = Any(first.Task, second.Task);
        if (x >= 0) first.SetResult();
        else second.SetResult();
        int id = race.GetAwaiter().GetResult();
        if (all.IsCompleted) return -59;
        if (x >= 0) second.SetResult();
        else first.SetResult();
        return unchecked((id << 8) + all.GetAwaiter().GetResult() + x);
    }

    public static int RemoveOther(int x)
    {
        var first = new TaskCompletionSource();
        var other = new TaskCompletionSource();
        var one = Any(first.Task, other.Task);
        var two = Any(other.Task, first.Task);
        first.SetResult();
        return unchecked(one.Result * 3 + two.Result + x);
    }

    public static int Error(int x)
    {
        var first = new TaskCompletionSource();
        var last = new TaskCompletionSource();
        var joined = All(first.Task, last.Task);
        var cause = new ArgumentException();
        // Non-generic WhenAll reports the first observed failure even
        // though the other input precedes it in the original array.
        first.SetException(cause);
        last.SetException(new InvalidOperationException());
        try { return joined.GetAwaiter().GetResult(); }
        catch (ArgumentException e) { return e == cause ? x ^ 47 : -17; }
    }

    public static int Cancel(int x)
    {
        var first = new TaskCompletionSource();
        var last = new TaskCompletionSource();
        var joined = All(first.Task, last.Task);
        last.SetCanceled();
        first.SetResult();
        try { return joined.GetAwaiter().GetResult(); }
        catch (TaskCanceledException) { return x ^ 73; }
    }

    public static int Complete(int x)
    {
        var first = Task.CompletedTask;
        var other = new TaskCompletionSource();
        var all = All(first, first);
        var race = Any(other.Task, first);
        return unchecked(x + all.GetAwaiter().GetResult() + race.GetAwaiter().GetResult());
    }
}
