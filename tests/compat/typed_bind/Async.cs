using System;
using System.Threading;
using System.Threading.Tasks;

public static class AsyncBindings
{
    public static TaskCompletionSource Signal() => new();
    public static Task Completion(TaskCompletionSource source) => source.Task;
    public static void Complete(TaskCompletionSource source) => source.SetResult();
    public static bool TryComplete(TaskCompletionSource source) => source.TrySetResult();
    public static TaskCompletionSource<int> New() => new();
    public static TaskCompletionSource<uint> WrongResult() => new();
    public static TaskCompletionSource<int> WithState(object state) => new(state);
    public static Task<int> TaskOf(TaskCompletionSource<int> source) => source.Task;
    public static void Set(TaskCompletionSource<int> source, int value) => source.SetResult(value);
    public static bool TrySet(TaskCompletionSource<int> source, int value) => source.TrySetResult(value);
    public static void Fault(TaskCompletionSource<int> source, Exception ex) => source.SetException(ex);
    public static bool TryFault(TaskCompletionSource<int> source, Exception ex) => source.TrySetException(ex);
    public static void Cancel(TaskCompletionSource<int> source) => source.SetCanceled();
    public static bool TryCancel(TaskCompletionSource<int> source) => source.TrySetCanceled();
    public static bool WithToken(TaskCompletionSource<int> source, CancellationToken token)
        => source.TrySetCanceled(token);

    public static async Task<int> Direct(Task<int> task) => await task;
    public static async Task<int> Configured(Task<int> task) => await task.ConfigureAwait(false);
}

public static class AsyncJoins
{
    public static async Task Relay(Task source) => await source;
    public static async Task<int> Race(Task source) => (await Task.WhenAny(source, source)).IsCompleted ? 1 : 0;
    public static async Task<int> All(Task<int> task) => (await Task.WhenAll(new Task<int>[] { task, task }))[0];
    public static async Task<int> Any(Task<int> task) => (await Task.WhenAny(task, task)).Result;
}
