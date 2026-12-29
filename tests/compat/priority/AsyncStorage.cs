using System;
using System.Threading.Tasks;

public static class AsyncStorageCases
{
    private static async Task<int> Relay(Task<int> source)
    {
        GC.Collect();
        int n = await source;
        GC.Collect();
        return unchecked(n + 3);
    }

    private static async Task<int> Silent(Task<int> source)
    {
        int n = await source.ConfigureAwait(false);
        GC.Collect();
        return unchecked(n * 3);
    }

    public static int Independent(int x)
    {
        var left = new TaskCompletionSource<int>();
        var right = new TaskCompletionSource<int>();
        var a = Relay(left.Task);
        var b = Relay(right.Task);
        var c = Silent(left.Task);
        GC.Collect();
        if (a.IsCompleted || b.IsCompleted || c.IsCompleted) return 71;
        right.SetResult(unchecked(x + 11));
        GC.Collect();
        if (a.IsCompleted || b.Result != unchecked(x + 14) || c.IsCompleted) return 72;
        // Multiple continuations may finish at different times on .NET.
        // Observe their results without assuming a scheduler order.
        left.SetResult(x);
        return unchecked(a.Result * 5 + b.Result * 11 + c.Result * 17);
    }

    public static int Chained(int x)
    {
        var tcs = new TaskCompletionSource<int>();
        var a = Relay(tcs.Task);
        var b = Relay(a);
        var c = Silent(b);
        var d = Relay(c);
        GC.Collect();
        tcs.SetResult(x);
        GC.Collect();
        return unchecked(d.Result - c.Result + b.Result - a.Result + d.Result);
    }

    public static int FanOut(int x)
    {
        var tcs = new TaskCompletionSource<int>();
        var a = Silent(tcs.Task);
        var b = Silent(tcs.Task);
        var c = Relay(tcs.Task);
        var d = Relay(tcs.Task);
        GC.Collect();
        tcs.SetResult(x);
        GC.Collect();
        if (a.Result != b.Result || c.Result != d.Result) return 71;
        return unchecked(b.Result + 19 * d.Result);
    }

    public static int Synchronous(int x)
    {
        var a = Relay(Task.FromResult(x));
        var b = Silent(a);
        GC.Collect();
        return unchecked(a.Result - b.Result);
    }
}

public static class AsyncArrayRootsCases
{
    private static async Task<int> Trigger(Task<int> input)
    {
        int result = await input;
        GC.Collect();
        return unchecked(result + 13);
    }

    public static int DuringResume(int x)
    {
        var tasks = new Task<int>[2];
        tasks[0] = Task.FromResult(x);
        tasks[1] = Task.FromResult(~x);
        var a = Task.WhenAll<int>(tasks).GetAwaiter();
        var b = Task.WhenAll<int>(tasks);
        var parent = new TaskCompletionSource<int>();
        var first = Trigger(parent.Task);
        var last = Trigger(first);
        GC.Collect();
        parent.SetResult(x);
        if (a.GetResult()[0] != x || b.Result[1] != ~x) return 91;
        return unchecked(last.Result * 31 + a.GetResult()[1] + b.Result[0]);
    }
}
