using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Runtime.Loader;
using System.Threading;
using System.Threading.Tasks;

// One dedicated worker and a FIFO queue give repeated physical-thread use.
// No inlining and no assumptions about the default thread pool.
sealed class Worker : TaskScheduler, IDisposable
{
    readonly BlockingCollection<Task> queue = new();
    readonly Thread thread;

    public Worker()
    {
        thread = new Thread(() =>
        {
            foreach (Task task in queue.GetConsumingEnumerable()) TryExecuteTask(task);
        });
        thread.Start();
    }

    protected override IEnumerable<Task> GetScheduledTasks() => queue.ToArray();
    protected override void QueueTask(Task task) => queue.Add(task);
    protected override bool TryExecuteTaskInline(Task task, bool queued) => false;

    public Task Submit(Action action) =>
        Task.Factory.StartNew(action, CancellationToken.None, TaskCreationOptions.DenyChildAttach, this);

    public void Dispose()
    {
        queue.CompleteAdding();
        thread.Join();
        queue.Dispose();
    }
}

static class Program
{
    static readonly AsyncLocal<int> Logical = new();
    static int main;

    static void Observe(string label)
    {
        // Each observation loads a new image, including when reusing a worker.
        var context = new AssemblyLoadContext(null, isCollectible: true);
        try
        {
            var assembly = context.LoadFromAssemblyPath(typeof(IdentityProbe).Assembly.Location);
            var type = assembly.GetType(nameof(IdentityProbe), throwOnError: true);
            var visit = type.GetMethod(nameof(IdentityProbe.Visit)).CreateDelegate<Func<int, int>>();
            var add = type.GetMethod(nameof(IdentityProbe.Add)).CreateDelegate<Func<int, int>>();
            int id = Environment.CurrentManagedThreadId;
            bool stable = id > 0 && visit(0) == id && visit(2) == id && visit(5) == id;
            if (!stable) throw new InvalidOperationException(label);
            Console.WriteLine($"{label} {(id == main ? 1 : 0)} {ThreadWitness.Add(1)} {Logical.Value} {add(2)} {add(3)}");
        }
        finally
        {
            context.Unload();
        }
    }

    static void Nested(ExecutionContext saved, string label)
    {
        try
        {
            ExecutionContext.Run(saved, _ =>
            {
                Observe(label);
                Logical.Value = -99;
                throw new ApplicationException();
            }, null);
        }
        catch (ApplicationException) { return; }
        throw new InvalidOperationException("nested exception did not propagate");
    }

    static void Main()
    {
        main = Environment.CurrentManagedThreadId;
        using var worker = new Worker();
        Logical.Value = 17;
        ExecutionContext saved = ExecutionContext.Capture();
        Logical.Value = 41;
        Observe("main");
        Nested(saved, "main-nested");
        Observe("main-return");

        Task first = worker.Submit(() =>
        {
            Observe("worker");
            Nested(saved, "worker-nested");
            Observe("worker-return");
            Logical.Value = 91;
        });
        Task suppressed;
        using (ExecutionContext.SuppressFlow())
            suppressed = worker.Submit(() => Observe("worker-suppressed"));
        Logical.Value = 72;
        Task last = worker.Submit(() => Observe("worker-again"));
        Task.WaitAll(first, suppressed, last);
        Observe("main-again");
    }
}
