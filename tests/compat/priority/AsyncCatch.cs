#nullable disable
using System;
using System.Threading.Tasks;

public static class AsyncCatchCases
{
    static TaskCompletionSource<int> start;
    static TaskCompletionSource<int> reply;
    static TaskCompletionSource<int> cleanup;
    static int mode;
    static int events;

    static bool Select(InvalidOperationException error)
    {
        events = events * 10 + 2;
        GC.Collect();
        if (mode == 2) throw new DivideByZeroException();
        return mode != 1 && error.Message.Length == 6;
    }

    static async Task<int> Run()
    {
        events = 1;
        try
        {
            try
            {
                return await start.Task;
            }
            finally
            {
                events = events * 10 + 3;
            }
        }
        catch (InvalidOperationException error) when (Select(error))
        {
            events = events * 10 + 4;
            int n = await reply.Task.ConfigureAwait(false);
            GC.Collect();
            events = events * 10 + 5;
            if (n < 0 || n == int.MaxValue) throw;
            return unchecked(n + error.Message.Length);
        }
        finally
        {
            events = events * 10 + 6;
            int stamp = await cleanup.Task;
            events = events * 10 + stamp;
        }
    }

    public static int Nested(int x)
    {
        mode = x == 1 ? 1 : x == -1 ? 2 : 0;
        start = new TaskCompletionSource<int>();
        reply = new TaskCompletionSource<int>();
        cleanup = new TaskCompletionSource<int>();
        var original = new InvalidOperationException("source");
        var task = Run();
        if (task.IsCompleted || events != 1) return -101;
        // The filter must run before the inner finally, including when it throws.
        start.SetException(original);
        if (task.IsCompleted || events != (mode == 0 ? 1234 : 1236)) return -102;
        GC.Collect();
        reply.SetResult(x);
        if (task.IsCompleted || events != (mode == 0 ? 123456 : 1236)) return -103;
        GC.Collect();
        if (x == int.MaxValue) cleanup.SetException(new ArithmeticException("cleanup"));
        else cleanup.SetResult(7);
        GC.Collect();
        try { return unchecked(task.GetAwaiter().GetResult() + events); }
        catch (InvalidOperationException fault) { return fault == original ? events + 100 : -104; }
        catch (ArithmeticException fault) { return events + fault.Message.Length; }
    }

    private sealed class LocalError : Exception
    {
        public LocalError(string message) : base(message) { }
    }

    static async Task<int> HandlePair(Task<int> outer, Task<int> inner)
    {
        try
        {
            return await outer;
        }
        catch (Exception first)
        {
            try
            {
                return await inner;
            }
            catch (LocalError second) when (second != first)
            {
                int n = await reply.Task;
                GC.Collect();
                if (first == second) return -105;
                return unchecked(n + first.Message.Length * 10 + second.Message.Length);
            }
        }
    }

    public static int Pair(int x)
    {
        var outer = new TaskCompletionSource<int>();
        var inner = new TaskCompletionSource<int>();
        reply = new TaskCompletionSource<int>();
        var task = HandlePair(outer.Task, inner.Task);
        if (task.IsCompleted) return -106;
        outer.SetException(new InvalidOperationException("outer"));
        GC.Collect();
        if (task.IsCompleted) return -107;
        inner.SetException(new LocalError("second"));
        GC.Collect();
        if (task.IsCompleted) return -108;
        reply.SetResult(x);
        return task.GetAwaiter().GetResult();
    }

    static async Task<int> HoldData(Task<int> pause)
    {
        try
        {
            throw new InvalidOperationException();
        }
        catch (InvalidOperationException caught)
        {
            // No faulted input task owns this exception while the catch is suspended.
            caught.Data["saved"] = 43;
            int value = await pause;
            GC.Collect();
            return unchecked(value + (int)caught.Data["saved"]);
        }
    }

    public static int CatchRoot(int x)
    {
        var pause = new TaskCompletionSource<int>();
        var task = HoldData(pause.Task);
        if (task.IsCompleted) return -109;
        GC.Collect();
        var inline = HoldData(Task.FromResult(x));
        if (!inline.IsCompletedSuccessfully || task.IsCompleted) return -110;
        pause.SetResult(x);
        int result = task.GetAwaiter().GetResult();
        return inline.Result == result ? result : -111;
    }

    public static int Recovery(int x) => unchecked(x + 9);
}
