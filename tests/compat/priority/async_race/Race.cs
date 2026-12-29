using System;
using System.Threading.Tasks;

public static class Race
{
    static TaskCompletionSource<int> left;
    static TaskCompletionSource<int> right;
    static TaskCompletionSource<int> tail;
    static TaskCompletionSource<int> spare;
    static Task<int> output;
    static int phase;
    static int errors;

    static void Reset()
    {
        phase = 1;
        errors = 0;
        right = new TaskCompletionSource<int>();
        left = new TaskCompletionSource<int>();
        tail = new TaskCompletionSource<int>();
        spare = new TaskCompletionSource<int>();
    }

    static async Task<int> Direct()
    {
        var items = new Task<int>[] { right.Task, left.Task, right.Task };
        var choice = Task.WhenAny(items);
        items[0] = tail.Task;
        items[2] = tail.Task;
        var winner = await choice;
        phase += 10;
        return (winner == left.Task ? 100 : 200) + winner.GetAwaiter().GetResult();
    }

    static async Task<int> Barrier()
    {
        var choice = Task.WhenAny(new Task<int>[] { left.Task, right.Task, left.Task });
        await Task.WhenAll(new Task[] { choice, tail.Task });
        phase += 10;
        GC.Collect();
        var winner = await choice;
        return (winner == left.Task ? 100 : 200) + winner.GetAwaiter().GetResult();
    }

    static async Task<int> Delayed()
    {
        var winner = await Task.WhenAny(new Task<int>[] { left.Task, right.Task });
        phase += 10;
        int bonus = await tail.Task;
        GC.Collect();
        phase += 100;
        return (winner == left.Task ? 100 : 200) + winner.GetAwaiter().GetResult() + bonus;
    }

    static async Task<int> Nested()
    {
        var pair = Task.WhenAll(new Task[] { left.Task, right.Task, left.Task });
        var winner = await Task.WhenAny(new Task[] { pair, spare.Task });
        phase += 10;
        int bonus = await tail.Task;
        GC.Collect();
        phase += 100;
        if (winner.IsFaulted) errors = winner.Exception.InnerExceptions.Count;
        winner.GetAwaiter().GetResult();
        return (winner == spare.Task ? 300 : 400) + bonus;
    }

    public static int Open(int x)
    {
        if (x == 0) { Reset(); output = Direct(); }
        return x + phase;
    }

    public static int WaitForPair(int x)
    {
        if (x == 0) { Reset(); output = Barrier(); }
        return x + phase;
    }

    public static int Hold(int x)
    {
        if (x == 0) { Reset(); output = Delayed(); }
        return x + phase;
    }

    public static int Combine(int x)
    {
        if (x == 0) { Reset(); output = Nested(); }
        return x + phase;
    }

    public static int L(int x)
    {
        if (x == 0) left.SetResult(7);
        return x + phase;
    }

    public static int R(int x)
    {
        if (x == 0) right.SetResult(11);
        return x + phase;
    }

    public static int FaultL(int x)
    {
        if (x == 0) left.SetException(new InvalidOperationException("left"));
        return x + phase;
    }

    public static int FaultR(int x)
    {
        if (x == 0) right.SetException(new DivideByZeroException("right"));
        return x + phase;
    }

    public static int Cancel(int x)
    {
        if (x == 0) left.SetCanceled();
        return x + phase;
    }

    public static int Tail(int x)
    {
        if (x == 0) tail.SetResult(2);
        return x + phase;
    }

    public static int Spare(int x)
    {
        if (x == 0) spare.SetResult(5);
        return x + phase;
    }

    public static int Poll(int x)
    {
        GC.Collect();
        return x + phase * 100 + (output.IsCompleted ? 4 : 0);
    }

    public static int Read(int x)
    {
        if (!output.IsCompleted) return -700;
        int n;
        try { n = output.GetAwaiter().GetResult(); }
        catch (OperationCanceledException) { n = output.IsCanceled ? 501 : -501; }
        catch (InvalidOperationException ex) { n = (output.IsFaulted ? 600 : -600) + ex.Message.Length; }
        catch (DivideByZeroException ex) { n = (output.IsFaulted ? 700 : -700) + ex.Message.Length; }
        return errors * 10000 + n + x;
    }

    public static int Guard(int x)
    {
        try
        {
            var tasks = new Task<int>[] { Task.FromResult(x), null };
            return Task.WhenAny(tasks).IsCompleted ? -2 : -3;
        }
        catch (ArgumentException) { return x + 31; }
    }

    public static int Capacity(int x)
    {
        int length = new Task<int>[1048574].Length;
        return x + length + (output.IsCompleted ? 1 : 0);
    }

    public static int Block(int x) => output.GetAwaiter().GetResult() + x;
}
