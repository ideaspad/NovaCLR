using System;
using System.Threading;
using System.Threading.Tasks;

public static class Task31Cases
{
    private static int Digest(string message)
    {
        int result = 0;
        for (int i = 0; i < message.Length; i++)
            result = unchecked(result * 31 + message[i]);
        return result;
    }

    public static int Start(int x)
    {
        Task task = x < 0 ? Task.CompletedTask : new TaskCompletionSource().Task;
        try { task.Start(); }
        catch (InvalidOperationException e) { return Digest(e.Message); }
        return 0;
    }

    public static int RunInline(int x)
    {
        Task task = x < 0 ? Task.CompletedTask : new TaskCompletionSource().Task;
        try { task.RunSynchronously(TaskScheduler.Current); }
        catch (InvalidOperationException e) { return Digest(e.Message); }
        return 0;
    }

    public static int DisposePending(int x)
    {
        var source = new TaskCompletionSource<int>();
        if (x > 0) source.SetResult(x);
        try { source.Task.Dispose(); }
        catch (InvalidOperationException e) { return Digest(e.Message); }
        return x;
    }

    public static int Scheduler(int x)
    {
        try { TaskScheduler.FromCurrentSynchronizationContext(); }
        catch (InvalidOperationException e) { return Digest(e.Message) ^ x; }
        return 0;
    }

    public static int FactoryConflict(int x)
    {
        try
        {
            new TaskFactory<int>(0, TaskContinuationOptions.ExecuteSynchronously | TaskContinuationOptions.LongRunning);
        }
        catch (ArgumentOutOfRangeException e) { return Digest(e.Message) ^ x; }
        return 0;
    }

    public static int Timeout(int x)
    {
        var invalid = TimeSpan.FromTicks(-20000);
        try
        {
            if (x > 0) Task.Delay(-2);
            else if (x == 0) Task.Delay(invalid);
            else Task.CompletedTask.WaitAsync(invalid);
        }
        catch (ArgumentOutOfRangeException e) { return Digest(e.Message); }
        return 0;
    }

    public static int NullElement(int x)
    {
        Task[] tasks = {Task.CompletedTask, null};
        try
        {
            if (x < 0) Task.WaitAll(tasks, 0);
            else Task.WaitAny(tasks, 0);
        }
        catch (ArgumentException e) { return Digest(e.Message) ^ x; }
        return 0;
    }
}
