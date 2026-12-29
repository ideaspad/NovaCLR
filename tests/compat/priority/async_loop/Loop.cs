using System;
using System.Threading.Tasks;

public static class Loop
{
    static TaskCompletionSource<int> gate;
    static TaskCompletionSource<int> cleanup;
    static TaskCompletionSource<int> seal;
    static Task<int> left;
    static Task<int> right;
    static ValueTask<int> observed;
    static int ticks;
    static int held;
    static int visits;
    static int cleaning;
    static int released;
    static int drained;

    static async Task<int> Simple(int id)
    {
        int sum = id;
        for (int index = 0; index < 3; ++index)
        {
            int delta = await gate.Task;
            GC.Collect();
            visits += 1;
            sum += (index + 1) * delta + id;
        }
        return sum;
    }

    static async Task<int> Worker(int id)
    {
        held |= id;
        int sum = id;
        try
        {
            for (int index = 0; index < 3; ++index)
            {
                int delta = await gate.Task;
                GC.Collect();
                visits += 1;
                sum += (index + 1) * delta + id;
            }
            return sum;
        }
        finally
        {
            try
            {
                cleaning += 1;
                int n = await cleanup.Task.ConfigureAwait(true);
                GC.Collect();
                int last = await new ValueTask<int>(seal.Task);
                if (last + n == 0) throw new ArithmeticException("seal");
            }
            finally
            {
                GC.Collect();
                if ((held & id) == 0) throw new InvalidOperationException("released twice");
                held &= ~id;
                released += 1;
            }
        }
    }

    static async ValueTask<int> Observe()
    {
        try
        {
            await Task.WhenAll(new Task[] { left, right });
            return 100 * left.GetAwaiter().GetResult() + right.GetAwaiter().GetResult();
        }
        catch (OperationCanceledException) { return 501; }
        catch (InvalidOperationException ex) { return 600 + ex.Message.Length; }
        catch (DivideByZeroException ex) { return 700 + ex.Message.Length; }
        catch (ArithmeticException ex) { return 800 + ex.Message.Length; }
        finally
        {
            GC.Collect();
            drained += 1;
        }
    }

    static int Snapshot()
    {
        return held * 100000 + visits * 10000 + cleaning * 1000 + released * 100 + drained * 10 +
               (left.IsCompleted ? 1 : 0) + (right.IsCompleted ? 2 : 0) + (observed.IsCompleted ? 4 : 0);
    }

    static void Reset()
    {
        if (held != 0) throw new InvalidOperationException("lease still held");
        ticks = visits = cleaning = released = drained = 0;
        gate = new TaskCompletionSource<int>();
        cleanup = new TaskCompletionSource<int>();
        seal = new TaskCompletionSource<int>();
    }

    public static int Control(int x)
    {
        if (x == 0)
        {
            Reset();
            left = Simple(1);
            right = Simple(2);
            observed = Observe();
        }
        return x + Snapshot();
    }

    public static int Start(int x)
    {
        if (x == 0)
        {
            Reset();
            left = Worker(1);
            right = Worker(2);
            observed = Observe();
        }
        return x + Snapshot();
    }

    public static int Step(int x)
    {
        if (x == 0)
        {
            var prior = gate;
            gate = new TaskCompletionSource<int>();
            prior.SetResult(++ticks);
            if (prior.TrySetResult(123)) throw new InvalidOperationException("completed twice");
        }
        return x + Snapshot();
    }

    public static int Cancel(int x)
    {
        if (x == 0) gate.SetCanceled();
        return x + Snapshot();
    }

    public static int Fail(int x)
    {
        if (x == 0) gate.SetException(new InvalidOperationException("body"));
        return x + Snapshot();
    }

    public static int Finish(int x)
    {
        if (x == 0) cleanup.SetResult(4);
        return x + Snapshot();
    }

    public static int Abort(int x)
    {
        if (x == 0) cleanup.SetCanceled();
        return x + Snapshot();
    }

    public static int Replace(int x)
    {
        if (x == 0) cleanup.SetException(new DivideByZeroException("close"));
        return x + Snapshot();
    }

    public static int Seal(int x)
    {
        if (x == 0) seal.SetResult(5);
        return x + Snapshot();
    }

    public static int Reject(int x)
    {
        if (x == 0) seal.SetResult(-4);
        return x + Snapshot();
    }

    public static int Poll(int x)
    {
        GC.Collect();
        return x + Snapshot();
    }

    public static int Read(int x)
    {
        if (!observed.IsCompleted) return -1;
        int a = left.IsCanceled ? 2 : left.IsFaulted ? 1 : 0;
        int b = right.IsCanceled ? 2 : right.IsFaulted ? 1 : 0;
        return x + a * 100000 + b * 10000 + observed.GetAwaiter().GetResult();
    }

    public static int Block(int x) => left.GetAwaiter().GetResult() + x;

    public static int Orphan(int x)
    {
        gate = new TaskCompletionSource<int>();
        return x;
    }
}
