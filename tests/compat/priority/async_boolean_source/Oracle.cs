using System;
using System.Collections.Generic;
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
    // Use inline posts for ordinary promises. For async promises, deliver
    // every post after recording the return value and before the next call.
    sealed class OwnerContext(bool deferred) : SynchronizationContext
    {
        readonly int owner = Environment.CurrentManagedThreadId;

        readonly Queue<(SendOrPostCallback Callback, object State)> queue = new();

        public void Drain()
        {
            while (queue.TryDequeue(out var work)) work.Callback(work.State);
        }

        public override void Post(SendOrPostCallback callback, object state)
        {
            if (Environment.CurrentManagedThreadId != owner) throw new InvalidOperationException();
            if (deferred) queue.Enqueue((callback, state));
            else callback(state);
        }
    }

    static OwnerContext Context;

    static void Row(Func<int, int> method)
    {
        Console.Write("Source\t" + method.Method.Name);
        foreach (int x in new int[] { 0, 1, -1, int.MinValue, int.MaxValue })
        {
            int observed = method(x);
            Context.Drain();
            Console.Write("\t" + observed);
        }
        Console.WriteLine();
    }

    static void Round(bool deferred, params Func<int, int>[] commands)
    {
        Context = new OwnerContext(deferred);
        SynchronizationContext.SetSynchronizationContext(Context);
        foreach (var command in commands) Row(command);
        Row(Source.Read);
        Row(Source.Poll);
        Row(Source.Read);
        Row(Source.Late);
        Row(Source.Read);
    }

    static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        Console.WriteLine(Environment.Version);
        Round(false, Source.Begin, Source.Early, Source.Yes, Source.Repeat, Source.Transfer, Source.Poll, Source.Release);
        Round(false, Source.Begin, Source.Release, Source.No, Source.Transfer, Source.Repeat);
        Round(false, Source.Begin, Source.Cancel, Source.Transfer, Source.Repeat);
        Round(false, Source.Begin, Source.TryCancel, Source.Repeat, Source.TryTransfer);
        Round(false, Source.Begin, Source.Fail, Source.Transfer, Source.Repeat);
        Round(false, Source.Begin, Source.Multiple, Source.Repeat, Source.TryTransfer);
        Round(true, Source.Queued, Source.No, Source.Transfer, Source.Release);
        Round(true, Source.Queued, Source.TryYes, Source.TryTransfer, Source.Release);
        Round(true, Source.Queued, Source.Cancel, Source.Repeat, Source.Transfer);
        Round(true, Source.Queued, Source.Fail, Source.TryTransfer, Source.Repeat);
        Round(false, Source.Begin, Source.Yes, Source.Transfer, Source.Release);

        using var reference = new StreamWriter("reference.tsv");
        var source = new TaskCompletionSource<bool>();
        foreach (var fun in new Delegate[] {
            new Action<bool>(source.SetResult),
            new Action<CancellationToken>(source.SetCanceled), new Action<Exception>(source.SetException),
            new Func<Exception, bool>(source.TrySetException),
            new Func<IEnumerable<Exception>, bool>(source.TrySetException),
            new Func<bool, bool>(source.TrySetResult), new Func<bool>(source.TrySetCanceled),
            new Action<Task<bool>>(source.SetFromTask), new Func<Task<bool>, bool>(source.TrySetFromTask) })
        {
            var m = fun.Method;
            var il = m.GetMethodBody()!.GetILAsByteArray()!;
            reference.WriteLine($"{m.Module.Name}\t{m.Module.ModuleVersionId}\t{m.MetadataToken:X8}\t{m.Name}\t" +
                                $"{il.Length}\t{Convert.ToHexString(SHA256.HashData(il))}");
        }
        const BindingFlags flags = BindingFlags.NonPublic | BindingFlags.Instance;
        using var methods = new StreamWriter("methods.tsv");
        using var fields = new StreamWriter("fields.tsv");
        foreach (var method in typeof(Source).GetMethods(BindingFlags.Static | BindingFlags.NonPublic |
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
