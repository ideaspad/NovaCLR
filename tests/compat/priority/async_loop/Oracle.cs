using System;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Security.Cryptography;
using System.Threading;
using System.Threading.Tasks;

static class Oracle
{
    // Match the host's single-owner dispatch contract. The default .NET
    // scheduler may run sibling continuations concurrently on worker threads.
    sealed class OwnerContext : SynchronizationContext
    {
        readonly int owner = Environment.CurrentManagedThreadId;

        public override void Post(SendOrPostCallback callback, object state)
        {
            if (Environment.CurrentManagedThreadId != owner) throw new InvalidOperationException();
            callback(state);
        }
    }

    static void Row(Func<int, int> method)
    {
        Console.Write("Loop\t" + method.Method.Name);
        foreach (int x in new int[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + method(x));
        Console.WriteLine();
    }

    static void Round(params Func<int, int>[] commands)
    {
        foreach (var command in commands) Row(command);
        Row(Loop.Poll);
        Row(Loop.Read);
    }

    static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        SynchronizationContext.SetSynchronizationContext(new OwnerContext());
        Console.WriteLine(Environment.Version);
        Round(Loop.Control, Loop.Step, Loop.Step, Loop.Step);
        Round(Loop.Start, Loop.Step, Loop.Step, Loop.Poll, Loop.Step, Loop.Finish, Loop.Poll, Loop.Seal);
        Round(Loop.Start, Loop.Step, Loop.Cancel, Loop.Finish, Loop.Seal);
        Round(Loop.Start, Loop.Step, Loop.Step, Loop.Fail, Loop.Finish, Loop.Seal);
        Round(Loop.Start, Loop.Cancel, Loop.Replace);
        Round(Loop.Start, Loop.Step, Loop.Fail, Loop.Abort);
        Round(Loop.Start, Loop.Step, Loop.Cancel, Loop.Finish, Loop.Reject);
        Round(Loop.Start, Loop.Step, Loop.Step, Loop.Step, Loop.Finish, Loop.Seal);

        using var reference = new StreamWriter("reference.tsv");
        var source = new TaskCompletionSource<int>();
        foreach (var fun in new Delegate[] {
            new Func<Task[], Task>(Task.WhenAll), new Action<int>(source.SetResult),
            new Action(source.SetCanceled), new Action<Exception>(source.SetException),
            new Func<TaskAwaiter<int>>(source.Task.GetAwaiter) })
        {
            var m = fun.Method;
            var il = m.GetMethodBody()!.GetILAsByteArray()!;
            reference.WriteLine($"{m.Module.Name}\t{m.Module.ModuleVersionId}\t{m.MetadataToken:X8}\t{m.Name}\t" +
                                $"{il.Length}\t{Convert.ToHexString(SHA256.HashData(il))}");
        }
        const BindingFlags flags = BindingFlags.NonPublic | BindingFlags.Instance;
        using var methods = new StreamWriter("methods.tsv");
        using var fields = new StreamWriter("fields.tsv");
        foreach (var method in typeof(Loop).GetMethods(BindingFlags.Static | BindingFlags.NonPublic |
                                                       BindingFlags.Public | BindingFlags.DeclaredOnly))
        {
            var machine = method.GetCustomAttribute<AsyncStateMachineAttribute>()?.StateMachineType;
            var fn = machine?.GetMethod("MoveNext", flags) ?? method;
            methods.WriteLine($"{method.Name}\t{fn.MetadataToken:X8}\t" +
                              Convert.ToHexString(fn.GetMethodBody()!.GetILAsByteArray()!));
            if (machine == null) continue;
            foreach (var field in machine.GetFields(flags))
                fields.WriteLine($"{method.Name}\t{field.MetadataToken:X8}\t{field.Name}\t" +
                                 Convert.ToHexString(field.Module.ResolveSignature(field.MetadataToken)));
        }
    }
}
