using System;
using System.Threading.Tasks;

public static class TaskResumeCases
{
    static async Task<int> Twice(Task<int> first, Task<int> next)
    {
        int left = await first.ConfigureAwait(false);
        int right = await next.ConfigureAwait(false);
        return unchecked(left * 31 + right);
    }

    public static int ResumeTwice(int x)
    {
        var first = new TaskCompletionSource<int>();
        var next = new TaskCompletionSource<int>();
        var output = Twice(first.Task, next.Task);
        if (output.IsCompleted) return 101;
        GC.Collect();
        first.SetResult(x);
        if (output.IsCompleted) return 103;
        GC.Collect();
        next.SetResult(~x);
        return output.IsCompletedSuccessfully ? output.GetAwaiter().GetResult() : 107;
    }

    public static int NoSuspension(int x)
    {
        var output = Twice(Task.FromResult(~x), Task.FromResult(x));
        return output.IsCompletedSuccessfully ? output.Result : 109;
    }

    public static int SecondFault(int x)
    {
        var first = new TaskCompletionSource<int>();
        var next = new TaskCompletionSource<int>();
        var output = Twice(first.Task, next.Task);
        var error = new InvalidOperationException();
        first.SetResult(x);
        if (output.IsCompleted) return 113;
        next.SetException(error);
        if (!output.IsFaulted || output.Exception.InnerException != error) return 127;
        try { return output.GetAwaiter().GetResult(); }
        catch (InvalidOperationException seen) { return seen == error ? x ^ 137 : 139; }
    }

    public static int CancelFirst(int x)
    {
        var first = new TaskCompletionSource<int>();
        var output = Twice(first.Task, Task.FromResult(x));
        first.SetCanceled();
        if (!output.IsCanceled || output.Exception != null) return 149;
        try { return output.GetAwaiter().GetResult(); }
        catch (OperationCanceledException) { return x ^ 151; }
    }

    public static int Fanout(int x)
    {
        var source = new TaskCompletionSource<int>();
        var a = Twice(source.Task, Task.FromResult(3));
        var b = Twice(source.Task, Task.FromResult(7));
        if (a.IsCompleted || b.IsCompleted) return 157;
        source.SetResult(x);
        return a.GetAwaiter().GetResult() ^ b.GetAwaiter().GetResult();
    }
}
