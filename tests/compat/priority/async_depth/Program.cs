#nullable disable
using System;
using System.Globalization;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Threading.Tasks;
public static class SuspensionCases
{
    private sealed class Offset
    {
        public int Bias;

        public int Apply(Task<int> parent)
        {
            Bias = unchecked(Bias + 1);
            return unchecked(parent.GetAwaiter().GetResult() + Bias);
        }
    }

    public static int Mixed(int x)
    {
        var source = new TaskCompletionSource<int>();
        var chain = source.Task;
        var callback = new Func<Task<int>, int>(new Offset { Bias = x }.Apply);
        for (int i = 0; i < 256; ++i)
            chain = chain.ContinueWith(callback, TaskContinuationOptions.ExecuteSynchronously);
        var pending = Pass(chain);
        callback = null;
        GC.Collect();
        source.SetResult(x);
        return pending.GetAwaiter().GetResult();
    }

    private static async Task<int> Hold(Task<int> input)
    {
        int state = 11;
        try { return unchecked(state * 7 + await input.ConfigureAwait(false)); }
        catch(InvalidOperationException) { return -71; }
    }
    private static async Task<int> Pass(Task<int> input)
    {
        return unchecked((await input) * 3 + 17);
    }
    public static int Delayed(int x)
    {
        var tcs = new TaskCompletionSource<int>();
        var output = Hold(tcs.Task);
        if (output.IsCompleted) return -111;
        if (x == 0) tcs.SetException(new InvalidOperationException());
        else tcs.SetResult(x);
        return output.GetAwaiter().GetResult();
    }
    public static int Fault(int x)
    {
        var tcs = new TaskCompletionSource<int>();
        var error = new InvalidOperationException();
        var output = Pass(tcs.Task);
        tcs.SetException(error);
        try { return output.GetAwaiter().GetResult(); }
        catch(InvalidOperationException ex) { return ex == error ? x ^ 7 : 13; }
    }
    public static int Deep(int x)
    {
        var source = new TaskCompletionSource<int>();
        // This dependency depth exceeds the typed VM call stack limit.
        var previous = source.Task;
        for (int i = 0; i < 1024; i++) previous = Pass(previous);
        source.SetResult(x);
        return previous.GetAwaiter().GetResult();
    }
    public static int Immediate(int x) => Pass(Task.FromResult(x)).GetAwaiter().GetResult();
    // The .NET reference can discard a still-pending operation. NovaCLR
    // must reject work that would outlive this invocation.
    public static int Abandoned(int x)
    {
        var source = new TaskCompletionSource<int>();
        var task = Pass(source.Task);
        return task.IsCompleted ? x : ~x;
    }
}

public static class BuilderCases
{
    public static int BeforeResult(int x)
    {
        var b = AsyncTaskMethodBuilder<int>.Create();
        var task = b.Task;
        if (task.IsCompleted) return -42;
        b.SetResult(x);
        try { b.SetResult(47); }
        catch (InvalidOperationException) { return task.GetAwaiter().GetResult() ^ 17; }
        return -19;
    }
    public static int AfterResult(int x)
    {
        var b = AsyncTaskMethodBuilder<int>.Create();
        b.SetResult(x);
        return b.Task.GetAwaiter().GetResult();
    }
    public static int Faulted(int x)
    {
        var b = AsyncTaskMethodBuilder<int>.Create();
        var task = b.Task;
        var error = new ArgumentException("test");
        b.SetException(error);
        try { return task.GetAwaiter().GetResult(); }
        catch (ArgumentException e) { return e == error ? x : -21; }
    }
    public static int Configured(int x)
    {
        var tcs = new TaskCompletionSource<int>();
        var awaiter = tcs.Task.ConfigureAwait(x >= 0).GetAwaiter();
        if (awaiter.IsCompleted) return -31;
        tcs.SetResult(x);
        return awaiter.IsCompleted ? awaiter.GetResult() : -78;
    }
}


internal static class Program
{
    private static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var type in new[] { typeof(SuspensionCases), typeof(BuilderCases) })
        {
            foreach (var method in type.GetMethods(BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly))
            {
                var run = method.CreateDelegate<Func<int, int>>();
                Console.WriteLine($"{type.Name}\t{method.Name}\t{string.Join("\t", inputs.Select(run))}");
            }
        }
        using var records = new StreamWriter("machines.tsv");
        foreach (var method in typeof(SuspensionCases).GetMethods(BindingFlags.NonPublic | BindingFlags.Static))
        {
            var machine = method.GetCustomAttribute<AsyncStateMachineAttribute>()?.StateMachineType;
            if (machine == null) continue;
            var body = machine.GetMethod("MoveNext", BindingFlags.Instance | BindingFlags.NonPublic)!;
            records.WriteLine($"{method.Name}\t{machine.FullName}::MoveNext\t{body.MetadataToken:X8}");
        }
    }
}
