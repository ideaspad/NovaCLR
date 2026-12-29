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
        Console.Write("Chain\t" + method.Method.Name);
        foreach (int x in new int[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + method(x));
        Console.WriteLine();
    }

    static void Round(params Func<int, int>[] commands)
    {
        foreach (var command in commands) Row(command);
        Row(Chain.Read);
        Row(Chain.Poll);
        Row(Chain.Read);
    }

    static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        Console.WriteLine(Environment.Version);
        Round(Chain.Inline);
        Round(Chain.Ready);
        Round(Chain.Warm, Chain.Poll, Chain.Open, Chain.Finish);
        Round(Chain.Begin, Chain.Open, Chain.Poll, Chain.Supply, Chain.Finish);
        Round(Chain.Begin, Chain.Supply, Chain.Poll, Chain.Open, Chain.Finish);
        Round(Chain.Begin, Chain.Fail, Chain.Poll, Chain.Open, Chain.Finish);
        Round(Chain.Begin, Chain.Open, Chain.Cancel, Chain.Finish);
        Round(Chain.Begin, Chain.Cancel, Chain.Open, Chain.Replace);
        Round(Chain.Begin, Chain.Open, Chain.Fail, Chain.Abort);
        Round(Chain.Ready);

        using var reference = new StreamWriter("reference.tsv");
        var value = new ValueTask<int>(27);
        foreach (var fun in new Delegate[] {
            new Func<ValueTask<int>>(value.Preserve), new Func<Task<int>>(value.AsTask),
            new Func<ValueTaskAwaiter<int>>(value.GetAwaiter),
            new Func<bool, ConfiguredValueTaskAwaitable<int>>(value.ConfigureAwait),
            new Func<int>(value.GetAwaiter().GetResult) })
        {
            var m = fun.Method;
            var il = m.GetMethodBody()!.GetILAsByteArray()!;
            reference.WriteLine($"{m.Module.Name}\t{m.Module.ModuleVersionId}\t{m.MetadataToken:X8}\t{m.Name}\t" +
                                $"{il.Length}\t{Convert.ToHexString(SHA256.HashData(il))}");
        }
        const BindingFlags flags = BindingFlags.NonPublic | BindingFlags.Instance;
        using var methods = new StreamWriter("methods.tsv");
        using var fields = new StreamWriter("fields.tsv");
        foreach (var method in typeof(Chain).GetMethods(BindingFlags.Static | BindingFlags.NonPublic |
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
