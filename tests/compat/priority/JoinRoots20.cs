using System;
using System.Threading.Tasks;

public static class JoinRoots20Cases
{
    public static int AwaiterOnly(int x)
    {
        var source = new TaskCompletionSource<int>();
        var inputs = new[] { source.Task, Task.FromResult(~x), source.Task };
        // No Task<int[]> local survives the collection. The copied awaiter
        // must observe the same result array before and after a collection.
        var awaiter = Task.WhenAll(inputs).GetAwaiter();
        var copy = awaiter;
        inputs[0] = null;
        inputs[2] = null;
        GC.Collect(0);
        if (awaiter.IsCompleted) return 11;
        source.SetResult(x);
        GC.Collect(1);
        GC.Collect();
        var result = copy.GetResult();
        if (result.Length != 3 || result[0] != result[2]) return 13;
        result[2] ^= 41;
        GC.Collect();
        var again = awaiter.GetResult();
        return again == result ? unchecked(again[0] * 17 + again[1] + again[2]) : 17;
    }

    public static int OverlappingSlices(int x)
    {
        var a = new TaskCompletionSource<int>();
        var b = new TaskCompletionSource<int>();
        var inputs = new[] { Task.FromResult(23), b.Task, a.Task, b.Task, Task.FromResult(29) };
        ReadOnlySpan<Task<int>> span = inputs;
        var first = Task.WhenAll<int>(span.Slice(1, 3));
        var second = Task.WhenAll<int>(span.Slice(2, 3)).GetAwaiter();
        inputs[1] = null;
        inputs[2] = null;
        inputs[3] = null;
        a.SetResult(x);
        GC.Collect();
        if (first.IsCompleted || second.IsCompleted) return 31;
        b.SetResult(~x);
        GC.Collect();
        var left = first.Result;
        var right = second.GetResult();
        if (left == right || left[0] != left[2] || left[1] != right[0]) return 37;
        right[1] = 0;
        return unchecked(left[0] * 31 + left[1] * 7 + left[2] + right[2]);
    }

    public static int WinnerAndAll(int x)
    {
        var a = new TaskCompletionSource<int>();
        var b = new TaskCompletionSource<int>();
        var inputs = new[] { a.Task, b.Task, a.Task };
        var winner = Task.WhenAny(inputs).GetAwaiter();
        var all = Task.WhenAll(inputs).GetAwaiter();
        inputs[0] = inputs[1] = inputs[2] = null;
        GC.Collect();
        b.SetResult(~x);
        GC.Collect();
        if (winner.GetResult() != b.Task || all.IsCompleted) return 43;
        a.SetResult(x);
        GC.Collect();
        var result = all.GetResult();
        if (winner.GetResult() != b.Task || result[0] != result[2]) return 47;
        return unchecked(winner.GetResult().Result * 23 + result[0] + result[1]);
    }

    public static int AwaiterKinds(int x)
    {
        var source = new TaskCompletionSource<int>();
        var immediate = new ValueTask<int>(x).GetAwaiter();
        var joined = Task.WhenAll(source.Task, Task.FromResult(~x));
        Task erased = joined;
        var signal = erased.GetAwaiter();
        var values = joined.GetAwaiter();
        GC.Collect();
        source.SetResult(unchecked(x + 3));
        GC.Collect();
        signal.GetResult();
        var result = values.GetResult();
        return unchecked(result[0] * 13 + result[1] + immediate.GetResult());
    }

    private static async Task<int> CollectAfter(Task<int> input)
    {
        var result = await input;
        GC.Collect();
        return unchecked(result + 5);
    }

    public static int DuringDispatch(int x)
    {
        var source = new TaskCompletionSource<int>();
        var first = Task.WhenAll(source.Task, Task.FromResult(53)).GetAwaiter();
        var sibling = CollectAfter(source.Task);
        var second = Task.WhenAll(sibling, source.Task).GetAwaiter();
        GC.Collect();
        source.SetResult(x);
        var resumed = sibling.Result;
        GC.Collect();
        var left = first.GetResult();
        var right = second.GetResult();
        if (right[0] != resumed || left[0] != right[1]) return 59;
        return unchecked(left[0] * 29 + left[1] + right[0]);
    }

    private static async Task<int> Gather(Task<int> first, Task<int> second)
    {
        int[] pair = await Task.WhenAll(new[] { first, second });
        GC.Collect(1);
        return unchecked(pair[0] * 37 + pair[1]);
    }

    private static async Task<int> Pick(Task<int> first, Task<int> second)
    {
        var winner = await Task.WhenAny(first, second);
        GC.Collect();
        return winner.Result;
    }

    public static int QueuedMachine(int x)
    {
        var a = new TaskCompletionSource<int>();
        var b = new TaskCompletionSource<int>();
        var gathered = Gather(a.Task, b.Task);
        var picked = Pick(a.Task, b.Task);
        // Completion of the last input also resumes a sibling which collects
        // before the queued WhenAll continuation reads its array.
        var sibling = CollectAfter(a.Task);
        b.SetResult(~x);
        GC.Collect();
        if (gathered.IsCompleted || picked.Result != ~x) return 61;
        a.SetResult(x);
        var observed = sibling.Result;
        GC.Collect();
        return unchecked(gathered.Result * 13 + picked.Result + observed);
    }
}
