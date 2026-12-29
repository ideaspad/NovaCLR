#nullable disable
using System;
using System.Threading.Tasks;

public static class AsyncUsingCases
{
    static TaskCompletionSource<int> body;
    static TaskCompletionSource<int> outer;
    static TaskCompletionSource<int> inner;
    static int log;

    private sealed class Resource : IAsyncDisposable
    {
        readonly int id;

        public Resource(int value)
        {
            id = value;
            log = log * 10 + id;
        }

        public async ValueTask DisposeAsync()
        {
            GC.Collect();
            log = log * 10 + id + 2;
            int value = id == 1 ? await outer.Task : await inner.Task;
            GC.Collect();
            if (id != 1 && id != 2) throw new InvalidOperationException();
            log = log * 10 + value;
        }
    }

    static async Task<int> Use()
    {
        await using var lease = new Resource(1);
        return await body.Task;
    }

    static async Task<int> Stack()
    {
        await using var first = new Resource(1);
        await using var second = new Resource(2);
        return await body.Task;
    }

    static void Prepare()
    {
        log = 0;
        body = new TaskCompletionSource<int>();
        outer = new TaskCompletionSource<int>();
        inner = new TaskCompletionSource<int>();
    }

    public static int Single(int x)
    {
        Prepare();
        var original = new InvalidOperationException("body");
        var replacement = new InvalidOperationException("release");
        var task = Use();
        if (task.IsCompleted || log != 1) return -101;
        GC.Collect();
        if (x == 0 || x == int.MaxValue) body.SetResult(x);
        else body.SetException(original);
        if (task.IsCompleted || log != 13) return -102;
        GC.Collect();
        if (x == -1 || x == int.MaxValue) outer.SetException(replacement);
        else if (x == int.MinValue) outer.SetCanceled();
        else outer.SetResult(5);
        GC.Collect();
        try { return unchecked(log + task.GetAwaiter().GetResult()); }
        catch (InvalidOperationException error)
        {
            if (error == original) return log + 100;
            return error == replacement ? log + 200 : -103;
        }
        catch (OperationCanceledException) { return task.IsCanceled ? log + 300 : -104; }
    }

    public static int Nested(int x)
    {
        Prepare();
        var original = new ArgumentException("work");
        var firstFailure = new ArgumentException("inner");
        var lastFailure = new ArgumentException("outer");
        var task = Stack();
        if (task.IsCompleted || log != 12) return -105;
        GC.Collect();
        if (x == 0) body.SetResult(9);
        else body.SetException(original);
        if (task.IsCompleted || log != 124) return -106;
        GC.Collect();
        if (x < 0) inner.SetException(firstFailure);
        else inner.SetResult(6);
        if (task.IsCompleted || log != (x < 0 ? 1243 : 12463)) return -107;
        GC.Collect();
        if (x == int.MinValue || x == int.MaxValue) outer.SetException(lastFailure);
        else outer.SetResult(5);
        try { return unchecked(log + task.GetAwaiter().GetResult()); }
        catch (ArgumentException error)
        {
            if (error == original) return log + 100;
            if (error == firstFailure) return log + 200;
            return error == lastFailure ? log + 300 : -108;
        }
    }

    // A pattern-based disposer can throw synchronously before producing
    // the awaitable. A null resource must skip disposal altogether.
    private sealed class OptionalResource
    {
        readonly int mode;

        public OptionalResource(int value) { mode = value; }

        public ValueTask DisposeAsync()
        {
            GC.Collect();
            log += 4;
            if (mode < 0) throw new ArgumentException("sync");
            return new ValueTask(outer.Task);
        }
    }

    static async Task<int> UseOptional(int mode)
    {
        await using OptionalResource lease = mode == 0 ? null : new OptionalResource(mode);
        log += 1;
        return await body.Task;
    }

    public static int Optional(int x)
    {
        Prepare();
        var task = UseOptional(x);
        if (task.IsCompleted || log != 1) return -109;
        GC.Collect();
        if (x == int.MinValue || x == int.MaxValue) body.SetCanceled();
        else body.SetResult(7);
        if (x == 0) return task.IsCompletedSuccessfully && log == 1 ? task.Result : -110;
        if (log != 5 || task.IsCompleted != (x < 0)) return -111;
        outer.SetResult(6);
        try { return task.GetAwaiter().GetResult() + log; }
        catch (ArgumentException error) { return log + error.Message.Length + 40; }
        catch (OperationCanceledException) { return task.IsCanceled ? log + 100 : -112; }
    }

    public static int Recovery(int x) => unchecked(x + 41);
}
