using System;
using System.Threading.Tasks;

public static class Join
{
    static TaskCompletionSource<int> left;
    static TaskCompletionSource<int> right;
    static Task<int> output;
    static int events;

    static async Task<int> All()
    {
        events += 1;
        try
        {
            // Snapshot order differs from the order in which source fields
            // appear. Repeated inputs share a single real completion.
            var tasks = new Task<int>[] { right.Task, left.Task, right.Task };
            var joined = Task.WhenAll(tasks);
            tasks[0] = left.Task;
            var values = await joined;
            GC.Collect();
            events += 10;
            return values[0] * 10000 + values[1] * 100 + values[2];
        }
        finally
        {
            events += 100;
        }
    }

    static async Task<int> Both()
    {
        events += 1;
        try
        {
            await Task.WhenAll(new Task[] { left.Task, right.Task });
            events += 10;
            return 37;
        }
        finally
        {
            events += 100;
        }
    }

    static async Task<int> First()
    {
        events += 1;
        var winner = await Task.WhenAny(left.Task, right.Task);
        GC.Collect();
        events += 20;
        return winner.GetAwaiter().GetResult();
    }

    static void Reset()
    {
        events = 0;
        right = new TaskCompletionSource<int>();
        left = new TaskCompletionSource<int>();
    }

    public static int Start(int x)
    {
        if (x == 0)
        {
            Reset();
            output = All();
        }
        return events + x;
    }

    public static int StartVoid(int x)
    {
        if (x == 0)
        {
            Reset();
            output = Both();
        }
        return events + x;
    }

    public static int StartAny(int x)
    {
        if (x == 0)
        {
            Reset();
            output = First();
        }
        return events + x;
    }

    public static int R(int x)
    {
        if (x == 0) right.SetResult(23);
        return events + x;
    }

    public static int L(int x)
    {
        if (x == 0) left.SetResult(11);
        return events + x;
    }

    public static int FaultL(int x)
    {
        if (x == 0) left.SetException(new InvalidOperationException("left"));
        return events + x;
    }

    public static int FaultR(int x)
    {
        if (x == 0) right.SetException(new DivideByZeroException("right"));
        return events + x;
    }

    public static int Cancel(int x)
    {
        if (x == 0) left.SetCanceled();
        return events + x;
    }

    public static int Poll(int x)
    {
        GC.Collect();
        return events * 100 + (left.Task.IsCompleted ? 1 : 0) + (right.Task.IsCompleted ? 2 : 0) +
            (output.IsCompleted ? 4 : 0) + x;
    }

    public static int Read(int x)
    {
        if (!output.IsCompleted) return -777;
        try { return output.GetAwaiter().GetResult() + x; }
        catch (OperationCanceledException) { return (output.IsCanceled ? 311 : -311) + x; }
        catch (InvalidOperationException e) { return (output.IsFaulted ? 411 : -411) + e.Message.Length + x; }
        catch (DivideByZeroException e) { return (output.IsFaulted ? 511 : -511) + e.Message.Length + x; }
    }

    // Only NovaCLR runs these probes. A pending source without a retained
    // completion right must not become accessible through a live sibling.
    public static int Orphan(int x)
    {
        var lost = new TaskCompletionSource<int>();
        return Task.WhenAll(new Task<int>[] { left.Task, lost.Task }).IsCompleted ? -1 : x;
    }

    public static int Block(int x) => output.GetAwaiter().GetResult() + x;
}
