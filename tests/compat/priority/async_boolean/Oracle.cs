using System;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Security.Cryptography;
using System.Threading.Tasks;

static class Oracle
{
    static void Row(Func<int, int> method)
    {
        Console.Write("Flags\t" + method.Method.Name);
        foreach (int x in new int[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + method(x));
        Console.WriteLine();
    }

    static void Round(params Func<int, int>[] commands)
    {
        foreach (var command in commands) Row(command);
        Row(Flags.Read);
        Row(Flags.Poll);
        Row(Flags.Read);
    }

    static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        Console.WriteLine(Environment.Version);
        Round(Flags.ReadyYes);
        Round(Flags.ReadyNo);
        Round(Flags.Begin, Flags.Open, Flags.Tail, Flags.Poll, Flags.Yes);
        Round(Flags.Begin, Flags.TailConfigured, Flags.Configure, Flags.No);
        Round(Flags.Begin, Flags.No, Flags.Open, Flags.Tail);
        Round(Flags.Begin, Flags.Configure, Flags.Tail, Flags.Fail);
        Round(Flags.Begin, Flags.TailConfigured, Flags.Cancel, Flags.Open);
        Round(Flags.ReadyNo);

        using var reference = new StreamWriter("reference.tsv");
        var value = new ValueTask<bool>(true);
        foreach (var fun in new Delegate[] {
            new Func<ValueTask<bool>>(value.Preserve), new Func<Task<bool>>(value.AsTask),
            new Func<ValueTaskAwaiter<bool>>(value.GetAwaiter),
            new Func<bool, ConfiguredValueTaskAwaitable<bool>>(value.ConfigureAwait),
            new Func<bool>(value.GetAwaiter().GetResult), new Func<TaskAwaiter<bool>>(value.AsTask().GetAwaiter) })
        {
            var m = fun.Method;
            var il = m.GetMethodBody()!.GetILAsByteArray()!;
            reference.WriteLine($"{m.Module.Name}\t{m.Module.ModuleVersionId}\t{m.MetadataToken:X8}\t{m.Name}\t" +
                                $"{il.Length}\t{Convert.ToHexString(SHA256.HashData(il))}");
        }
        const BindingFlags flags = BindingFlags.NonPublic | BindingFlags.Instance;
        using var methods = new StreamWriter("methods.tsv");
        using var fields = new StreamWriter("fields.tsv");
        foreach (var method in typeof(Flags).GetMethods(BindingFlags.Static | BindingFlags.NonPublic |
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
