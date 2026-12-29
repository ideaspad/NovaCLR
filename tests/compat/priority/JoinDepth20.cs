using System;
using System.Threading.Tasks;

// Consume the join through actual MoveNext bodies. No awaiter may resume
// after a different parent completes, and no losing wait may escape the call.
public static class JoinDepthCases
{
    private static async Task<int> All(Task<int> left, Task<int> right)
    {
        int[] result = await Task.WhenAll(new Task<int>[] { left, right, left });
        return unchecked(result[0] * 4 + result[1] - result[2]);
    }

    private static async Task<int> Any(Task<int> left, Task<int> right)
    {
        Task<int> winner = await Task.WhenAny(left, right);
        return unchecked(winner.GetAwaiter().GetResult() + 13);
    }

    public static int OrderedAll(int x)
    {
        var left = new TaskCompletionSource<int>();
        var right = new TaskCompletionSource<int>();
        var output = All(left.Task, right.Task);
        right.SetResult(~x);
        if (output.IsCompleted) return -71;
        left.SetResult(x);
        return output.GetAwaiter().GetResult();
    }

    public static int DetachLoser(int x)
    {
        var left = new TaskCompletionSource<int>();
        var right = new TaskCompletionSource<int>();
        var output = Any(left.Task, right.Task);
        if (output.IsCompleted) return -91;
        if (x < 0) left.SetResult(x);
        else right.SetResult(~x);
        return output.GetAwaiter().GetResult();
    }

    public static int ParallelRaces(int x)
    {
        var first = new TaskCompletionSource<int>();
        var last = new TaskCompletionSource<int>();
        var early = Any(first.Task, last.Task);
        var late = Any(last.Task, first.Task);
        var all = All(first.Task, last.Task);
        first.SetResult(x);
        int a = early.GetAwaiter().GetResult();
        int b = late.GetAwaiter().GetResult();
        last.SetResult(~x);
        return unchecked(all.GetAwaiter().GetResult() + a * 7 + b);
    }

    public static int RepeatedInput(int x)
    {
        var first = new TaskCompletionSource<int>();
        var output = Any(first.Task, first.Task);
        first.SetResult(x);
        return output.GetAwaiter().GetResult();
    }

    public static int QueuedLoser(int x)
    {
        var start = new TaskCompletionSource<int>();
        // Both producers become runnable during one dispatch. Either can
        // win on CoreCLR, so give them the same inputs and result.
        var left = All(start.Task, start.Task);
        var right = All(start.Task, start.Task);
        var race = Any(left, right);
        start.SetResult(x);
        return race.GetAwaiter().GetResult();
    }

    public static int Canceled(int x)
    {
        var start = new TaskCompletionSource<int>();
        var other = new TaskCompletionSource<int>();
        var race = Any(start.Task, other.Task);
        var all = All(start.Task, other.Task);
        start.SetCanceled();
        if (all.IsCompleted) return -54;
        other.SetResult(x);
        try { return race.GetAwaiter().GetResult(); }
        catch (TaskCanceledException)
        {
            try { return all.GetAwaiter().GetResult(); }
            catch (TaskCanceledException) { return x ^ 111; }
        }
    }

    public static int FaultOrder(int x)
    {
        var first = new TaskCompletionSource<int>();
        var last = new TaskCompletionSource<int>();
        var output = All(first.Task, last.Task);
        var cause = new InvalidOperationException();
        last.SetException(new ArgumentException());
        first.SetException(cause);
        try { return output.GetAwaiter().GetResult(); }
        catch (InvalidOperationException error) { return error == cause ? x ^ 23 : -51; }
    }

    public static int Cascade(int x)
    {
        var first = new TaskCompletionSource<int>();
        var other = new TaskCompletionSource<int>();
        var current = first.Task;
        var value = Task.FromResult(3);
        for (int i = 0; i < 256; ++i)
            current = (i & 1) == 0 ? All(current, value) : Any(current, other.Task);
        first.SetResult(x);
        return current.GetAwaiter().GetResult();
    }

    public static int Completed(int x)
    {
        var first = Task.FromResult(x);
        var other = Task.FromResult(~x);
        return All(first, other).GetAwaiter().GetResult() ^ Any(other, first).GetAwaiter().GetResult();
    }
}
