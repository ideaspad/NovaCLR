using System;
using System.Threading.Tasks;

public static class Task18Cases
{
    sealed class Receiver
    {
        public int Seen;
        public int Apply(Task<int> parent)
        {
            Seen++;
            return unchecked(parent.GetAwaiter().GetResult() * 17 + Seen);
        }

        public int Recover(Task<int> parent)
        {
            Seen++;
            return parent.IsFaulted ? Seen + 31 : parent.Result;
        }

        public int Fail(Task<int> parent)
        {
            try { throw new InvalidOperationException(); }
            finally { Seen = parent.Result ^ 255; }
        }
    }

    public static int Direct(int x)
    {
        var receiver = new Receiver();
        Func<Task<int>, int> callback = receiver.Apply;
        return callback.Invoke(Task.FromResult(x)) ^ receiver.Seen;
    }

    public static int Chained(int x)
    {
        var receiver = new Receiver();
        var first = Task.FromResult(x).ContinueWith(receiver.Apply, TaskContinuationOptions.ExecuteSynchronously);
        var second = first.ContinueWith(receiver.Apply, TaskContinuationOptions.ExecuteSynchronously);
        return second.IsCompletedSuccessfully && receiver.Seen == 2 ? second.Result : 0;
    }

    public static int Recover(int x)
    {
        var receiver = new Receiver();
        var parent = x < 0 ? Task.FromException<int>(new InvalidOperationException()) : Task.FromResult(x);
        var child = parent.ContinueWith(receiver.Recover, TaskContinuationOptions.ExecuteSynchronously);
        return receiver.Seen ^ child.GetAwaiter().GetResult();
    }

    public static int Rethrow(int x)
    {
        var receiver = new Receiver();
        var error = new TaskSchedulerException();
        var parent = Task.FromException<int>(error);
        var child = parent.ContinueWith(receiver.Apply, TaskContinuationOptions.ExecuteSynchronously);
        if (!child.IsFaulted || child.Exception.InnerException != error) return 0;
        try { return child.GetAwaiter().GetResult(); }
        catch (TaskSchedulerException seen) { return seen == error ? (receiver.Seen ^ x) : 0; }
    }

    public static int Wrapped(int x)
    {
        var receiver = new Receiver();
        var child = Task.FromResult(x).ContinueWith(receiver.Fail, TaskContinuationOptions.ExecuteSynchronously);
        if (!child.IsCompleted || !child.IsFaulted) return 0;
        try { child.Wait(); return 1; }
        catch (AggregateException aggregate)
        {
            return aggregate.InnerException == child.Exception.InnerException ? receiver.Seen : 0;
        }
    }

    public static int Slice(int x)
    {
        var tasks = new Task<int>[4];
        tasks[1] = Task.FromResult(x);
        tasks[2] = Task.FromResult(~x);
        ReadOnlySpan<Task<int>> span = tasks;
        var pair = span.Slice(1, 2);
        var results = Task.WhenAll<int>(pair).GetAwaiter().GetResult();
        return pair.Length == 2 && pair[0] == tasks[1] ? unchecked(results[0] * 31 + results[1]) : 0;
    }

    public static int Empty(int x)
    {
        var empty = ReadOnlySpan<Task<int>>.Empty;
        return empty.IsEmpty ? Task.WhenAll<int>(empty).Result.Length + x : 0;
    }

    public static int NullDelegate(int x)
    {
        try { return Task.FromResult(x).ContinueWith<int>(null, TaskContinuationOptions.ExecuteSynchronously).Result; }
        catch (ArgumentNullException) { return x ^ 73; }
    }
}
