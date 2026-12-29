#nullable disable
using System;
using System.Threading.Tasks;

public static class AsyncDisposeCases
{
    static TaskCompletionSource<int> body;
    static TaskCompletionSource<int> close;
    static int log;

    private sealed class Explicit : IAsyncDisposable
    {
        readonly int id;

        public Explicit(int value) { id = value; }

        public ValueTask DisposeAsync() { throw new ArgumentException("wrong slot"); }

        async ValueTask IAsyncDisposable.DisposeAsync()
        {
            GC.Collect();
            log = log * 10 + id;
            int value = await close.Task;
            GC.Collect();
            log = log * 10 + value + id;
        }
    }

    private class Parent : IAsyncDisposable
    {
        readonly int id;

        public Parent(int value) { id = value; }

        public ValueTask DisposeAsync()
        {
            GC.Collect();
            log = log * 10 + id;
            return new ValueTask(close.Task);
        }
    }

    private sealed class Child : Parent
    {
        public Child(int value) : base(value) { }

        public new ValueTask DisposeAsync() { throw new ArgumentException("hidden slot"); }
    }

    static async Task<int> UseExplicit()
    {
        await using IAsyncDisposable lease = new Explicit(2);
        log = 1;
        return await body.Task;
    }

    static async Task<int> UseInherited(int x)
    {
        await using IAsyncDisposable lease = x == 0 ? null : new Child(3);
        log = 1;
        return await body.Task;
    }

    static void Prepare()
    {
        log = 0;
        body = new TaskCompletionSource<int>();
        close = new TaskCompletionSource<int>();
    }

    public static int MethodImpl(int x)
    {
        Prepare();
        var original = new InvalidOperationException("body");
        var replacement = new InvalidOperationException("release");
        var task = UseExplicit();
        if (task.IsCompleted || log != 1) return -101;
        GC.Collect();
        if (x == 0 || x == int.MaxValue) body.SetResult(9);
        else body.SetException(original);
        if (task.IsCompleted || log != 12) return -102;
        GC.Collect();
        if (x == -1 || x == int.MaxValue) close.SetException(replacement);
        else if (x == int.MinValue) close.SetCanceled();
        else close.SetResult(5);
        GC.Collect();
        try { return log + task.GetAwaiter().GetResult(); }
        catch (InvalidOperationException error)
        {
            if (error == original) return log + 100;
            return error == replacement ? log + 200 : -103;
        }
        catch (OperationCanceledException) { return task.IsCanceled ? log + 300 : -104; }
    }

    public static int Inherited(int x)
    {
        Prepare();
        var task = UseInherited(x);
        if (task.IsCompleted || log != 1) return -105;
        GC.Collect();
        if (x == int.MinValue || x == int.MaxValue) body.SetCanceled();
        else body.SetResult(7);
        if (x == 0) return task.IsCompletedSuccessfully && log == 1 ? task.Result : -106;
        if (task.IsCompleted || log != 13) return -107;
        GC.Collect();
        if (x < 0) close.SetException(new ArgumentException("failed"));
        else close.SetResult(6);
        try { return task.GetAwaiter().GetResult() + log; }
        catch (ArgumentException error) { return log + error.Message.Length + 40; }
        catch (OperationCanceledException) { return task.IsCanceled ? log + 100 : -108; }
    }

    private class Virtual : IAsyncDisposable
    {
        public virtual ValueTask DisposeAsync() { throw new ArgumentException("base slot"); }
    }

    private sealed class Override : Virtual
    {
        readonly int id;

        public Override(int value) { id = value; }

        public override async ValueTask DisposeAsync()
        {
            log = log * 10 + id;
            GC.Collect();
            int result = await close.Task;
            log = log * 10 + id + result;
        }
    }

    static IAsyncDisposable Select(int x)
    {
        if (x == 0) return null;
        if (x < 0) return new Override(4);
        return new Child(3);
    }

    static async Task<int> UseSelected(int x)
    {
        await using var lease = Select(x);
        log = 1;
        return await body.Task;
    }

    public static int Selected(int x)
    {
        Prepare();
        var task = UseSelected(x);
        if (task.IsCompleted || log != 1) return -109;
        GC.Collect();
        body.SetResult(8);
        if (x == 0) return task.IsCompletedSuccessfully && log == 1 ? task.Result : -110;
        if (task.IsCompleted || log != (x < 0 ? 14 : 13)) return -111;
        GC.Collect();
        if (x == int.MinValue || x == int.MaxValue) close.SetCanceled();
        else close.SetResult(5);
        try { return task.GetAwaiter().GetResult() + log; }
        catch (OperationCanceledException) { return task.IsCanceled ? log + 100 : -112; }
    }

    static async Task<int> UseArgument(int bias, IAsyncDisposable item)
    {
        await using (item)
        {
            log = 1;
            return bias + await body.Task;
        }
    }

    public static int Argument(int x)
    {
        Prepare();
        IAsyncDisposable resource = Select(x);
        var task = UseArgument(6, resource);
        if (task.IsCompleted || log != 1) return -113;
        GC.Collect();
        body.SetResult(9);
        if (x == 0) return task.IsCompletedSuccessfully && log == 1 ? task.Result : -114;
        if (task.IsCompleted || log != (x < 0 ? 14 : 13)) return -115;
        GC.Collect();
        close.SetResult(2);
        return unchecked(task.GetAwaiter().GetResult() + log + x);
    }

    public static int Recovery(int x) => unchecked(x + 43);
}
