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
        Console.Write("Join\t" + method.Method.Name);
        foreach (int x in new int[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + method(x));
        Console.WriteLine();
    }

    static void Case(Func<int, int> open, Func<int, int> first, Func<int, int> last)
    {
        Row(open);
        Row(first);
        Row(Join.Poll);
        Row(last);
        Row(Join.Read);
    }

    static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        Console.WriteLine(Environment.Version);
        Case(Join.Start, Join.L, Join.R);
        Case(Join.Start, Join.R, Join.L);
        Case(Join.Start, Join.Cancel, Join.R);
        Case(Join.Start, Join.Cancel, Join.FaultR);
        Case(Join.Start, Join.FaultL, Join.FaultR);
        Case(Join.StartVoid, Join.FaultR, Join.FaultL);
        Case(Join.StartAny, Join.R, Join.L);
        Case(Join.Start, Join.L, Join.R);

        // This records the reference implementation only. The local
        // runtime uses its pre-existing task binding and completion path.
        using var methods = new StreamWriter("reference.tsv");
        foreach (var fun in new Delegate[] {
            new Func<Task<int>[], Task<int[]>>(Task.WhenAll<int>),
            new Func<Task[], Task>(Task.WhenAll),
            new Func<Task<int>, Task<int>, Task<Task<int>>>(Task.WhenAny<int>) })
        {
            var m = fun.Method;
            var il = m.GetMethodBody()!.GetILAsByteArray()!;
            methods.WriteLine($"{m.Module.Name}\t{m.Module.ModuleVersionId}\t{m.MetadataToken:X8}\t{m.Name}\t" +
                              $"{il.Length}\t{Convert.ToHexString(SHA256.HashData(il))}");
        }
        using var local = new StreamWriter("methods.tsv");
        foreach (var method in typeof(Join).GetMethods(BindingFlags.Static | BindingFlags.NonPublic |
                                                       BindingFlags.Public | BindingFlags.DeclaredOnly))
        {
            var machine = method.GetCustomAttribute<AsyncStateMachineAttribute>();
            var move = machine?.StateMachineType.GetMethod("MoveNext", BindingFlags.NonPublic | BindingFlags.Instance);
            var fn = move ?? method;
            local.WriteLine($"{method.Name}\t{fn.MetadataToken:X8}\t" +
                            Convert.ToHexString(fn.GetMethodBody()!.GetILAsByteArray()!));
        }
    }
}
