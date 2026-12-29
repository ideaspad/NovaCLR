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
        Console.Write("Race\t" + method.Method.Name);
        foreach (int x in new int[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + method(x));
        Console.WriteLine();
    }

    static void Case(Func<int, int> start, Func<int, int> first, Func<int, int> next, Func<int, int> finish)
    {
        Row(start);
        Row(first);
        Row(next);
        Row(Race.Poll);
        Row(finish);
        Row(Race.Read);
    }

    static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        Console.WriteLine(Environment.Version);
        Row(Race.Guard);
        Case(Race.Open, Race.R, Race.L, Race.Tail);
        Case(Race.Hold, Race.L, Race.R, Race.Tail);
        Case(Race.WaitForPair, Race.R, Race.L, Race.Tail);
        Case(Race.WaitForPair, Race.Cancel, Race.R, Race.Tail);
        Case(Race.WaitForPair, Race.Tail, Race.L, Race.R);
        Case(Race.WaitForPair, Race.FaultR, Race.L, Race.Tail);
        Case(Race.Combine, Race.FaultL, Race.FaultR, Race.Tail);
        Case(Race.Combine, Race.FaultR, Race.FaultL, Race.Tail);
        Case(Race.Combine, Race.Cancel, Race.R, Race.Tail);
        Case(Race.Combine, Race.R, Race.L, Race.Tail);
        Case(Race.Open, Race.L, Race.R, Race.Tail);
        Case(Race.Combine, Race.Spare, Race.L, Race.Tail);
        Row(Race.R);
        Row(Race.Read);
        Row(Race.Capacity);

        using var reference = new StreamWriter("reference.tsv");
        foreach (var fun in new Delegate[] {
            new Func<Task<int>[], Task<Task<int>>>(Task.WhenAny<int>),
            new Func<Task[], Task<Task>>(Task.WhenAny),
            new Func<Task[], Task>(Task.WhenAll) })
        {
            var m = fun.Method;
            var il = m.GetMethodBody()!.GetILAsByteArray()!;
            reference.WriteLine($"{m.Module.Name}\t{m.Module.ModuleVersionId}\t{m.MetadataToken:X8}\t{m.Name}\t" +
                                $"{il.Length}\t{Convert.ToHexString(SHA256.HashData(il))}");
        }
        const BindingFlags flags = BindingFlags.NonPublic | BindingFlags.Instance;
        using var methods = new StreamWriter("methods.tsv");
        using var fields = new StreamWriter("fields.tsv");
        foreach (var method in typeof(Race).GetMethods(BindingFlags.Static | BindingFlags.NonPublic |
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
