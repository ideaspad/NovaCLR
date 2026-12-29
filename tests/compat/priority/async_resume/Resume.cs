using System;
using System.Threading.Tasks;

public static class Resume
{
    static TaskCompletionSource<int> start;
    static TaskCompletionSource<int> cleanup;
    static Task<int> work;
    static ValueTask<int> observation;
    static int events;
    static int round;

    sealed class Marker
    {
        readonly int offset;
        internal Marker(int offset) { this.offset = offset; }

        internal int Stamp(int value)
        {
            GC.Collect();
            events = events * 10 + 3;
            if (value == 0) throw new DivideByZeroException("callback");
            return offset + value;
        }

        internal int Note(int value)
        {
            GC.Collect();
            events = events * 10 + 7;
            return value + offset;
        }
    }

    static async Task<int> SynchronousFinally(Func<int, int> stamp)
    {
        events = 1;
        try
        {
            int n = await start.Task;
            events = events * 10 + 2;
            return stamp(n);
        }
        finally
        {
            GC.Collect();
            events = events * 10 + 4;
        }
    }

    static async Task<int> AwaitFinally(Func<int, int> stamp)
    {
        events = 1;
        try
        {
            int n = await start.Task;
            events = events * 10 + 2;
            return stamp(n);
        }
        finally
        {
            GC.Collect();
            events = events * 10 + 4;
            int n = await cleanup.Task.ConfigureAwait(false);
            GC.Collect();
            events = events * 10 + n;
            if (n == 0) throw new ArithmeticException("cleanup");
        }
    }

    static async ValueTask<int> Observe(Task<int> task, Func<int, int> note)
    {
        try
        {
            int n = await task;
            return note(n);
        }
        catch (OperationCanceledException) { return note(200); }
        catch (InvalidOperationException ex) { return note(300 + ex.Message.Length); }
        catch (DivideByZeroException ex) { return note(400 + ex.Message.Length); }
        catch (ArithmeticException ex) { return note(500 + ex.Message.Length); }
        finally
        {
            GC.Collect();
            events = events * 10 + 8;
        }
    }

    static void Prepare()
    {
        round += 1;
        start = new TaskCompletionSource<int>();
        cleanup = new TaskCompletionSource<int>();
    }

    public static int Start(int x)
    {
        if (x == 0)
        {
            Prepare();
            work = AwaitFinally(new Marker(10 + round).Stamp);
            observation = Observe(work, new Marker(30 + round).Note);
        }
        return events + x;
    }

    public static int Control(int x)
    {
        if (x == 0)
        {
            Prepare();
            work = SynchronousFinally(new Marker(10 + round).Stamp);
            observation = Observe(work, new Marker(30 + round).Note);
        }
        return events + x;
    }

    public static int Publish(int x)
    {
        if (x == 0) start.SetResult(13);
        return events + x;
    }

    public static int Escape(int x)
    {
        if (x == 0) start.SetResult(0);
        return events + x;
    }

    public static int Reject(int x)
    {
        if (x == 0) start.SetException(new InvalidOperationException("first"));
        return events + x;
    }

    public static int Cancel(int x)
    {
        if (x == 0) start.SetCanceled();
        return events + x;
    }

    public static int Finish(int x)
    {
        if (x == 0) cleanup.SetResult(5);
        return events + x;
    }

    public static int ThrowInFinally(int x)
    {
        if (x == 0) cleanup.SetResult(0);
        return events + x;
    }

    public static int CleanupFault(int x)
    {
        if (x == 0) cleanup.SetException(new InvalidOperationException("cleanup-failed"));
        return events + x;
    }

    public static int CleanupCancel(int x)
    {
        if (x == 0) cleanup.SetCanceled();
        return events + x;
    }

    public static int Poll(int x)
    {
        GC.Collect();
        int flags = (start.Task.IsCompleted ? 1 : 0) + (cleanup.Task.IsCompleted ? 2 : 0) +
                    (work.IsCompleted ? 4 : 0) + (observation.IsCompleted ? 8 : 0);
        return events * 100 + flags + x;
    }

    public static int Inspect(int x)
    {
        if (!work.IsCompleted || !observation.IsCompleted) return -700;
        int n = observation.GetAwaiter().GetResult();
        GC.Collect();
        int code;
        try { code = work.GetAwaiter().GetResult(); }
        catch (OperationCanceledException) { code = work.IsCanceled ? 201 : -201; }
        catch (InvalidOperationException ex)
        {
            code = (work.IsFaulted ? 301 : -301) + ex.Message.Length;
            if (start.Task.IsFaulted)
            {
                // Cleanup either resumed the original fault, or replaced it
                // with a different instance of the same exception type.
                GC.Collect();
                try { start.Task.GetAwaiter().GetResult(); }
                catch (InvalidOperationException cause) { code += cause == ex ? 1000 : 2000; }
            }
        }
        catch (DivideByZeroException ex) { code = (work.IsFaulted ? 401 : -401) + ex.Message.Length; }
        catch (ArithmeticException ex) { code = (work.IsFaulted ? 501 : -501) + ex.Message.Length; }
        return n * 10000 + code + x;
    }

    public static int Wait(int x) => work.GetAwaiter().GetResult() + x;

    public static int Clear(int x)
    {
        start = null;
        cleanup = null;
        work = null;
        observation = new ValueTask<int>(x);
        events = 0;
        GC.Collect();
        return round + x;
    }

    public static int State(int x) => events * 100 + round + x;
}
