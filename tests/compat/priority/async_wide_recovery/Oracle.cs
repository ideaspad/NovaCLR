using System;
using System.IO;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Threading.Tasks;

static class Oracle
{
    static void Dump(StreamWriter output, MethodBase method)
    {
        var body = method.GetMethodBody()!.GetILAsByteArray()!;
        output.WriteLine($"{method.Module.Name}\t{method.MetadataToken:X8}\t" +
                         $"{method.DeclaringType!.FullName}::{method.Name}\t{Convert.ToHexString(body)}");
    }

    static void Main()
    {
        Console.WriteLine(Environment.Version);
        var cases = new Func<int, int>[]
        {
            Recovery.Mixed, Recovery.MeasureResult, Recovery.LongArgument, Recovery.DoubleArgument,
            Recovery.Start, Recovery.Fail, Recovery.Resume, Recovery.Finish
        };
        foreach (var test in cases)
        {
            Console.Write($"Recovery\t{test.Method.Name}");
            foreach (var x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + test(x));
            Console.WriteLine();
        }
        using var methods = new StreamWriter("methods.tsv");
        using var fields = new StreamWriter("fields.tsv");
        const BindingFlags flags = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly |
                                   BindingFlags.Instance | BindingFlags.Static;
        foreach (var method in typeof(Recovery).GetMethods(flags))
        {
            Dump(methods, method);
            var machine = method.GetCustomAttribute<AsyncStateMachineAttribute>()?.StateMachineType;
            if (machine != null)
            {
                Dump(methods, machine.GetMethod("MoveNext", flags)!);
                foreach (var field in machine.GetFields(flags))
                    fields.WriteLine($"{method.Name}\t{field.Name}\t{field.MetadataToken:X8}\t" +
                                     Convert.ToHexString(field.Module.ResolveSignature(field.MetadataToken)));
            }
        }
        using var core = new StreamWriter("core.tsv");
        var vt = typeof(ValueTask<>);
        foreach (var ctor in vt.GetConstructors(flags))
            if (ctor.GetParameters().Length == 1) Dump(core, ctor);
        foreach (var name in new[] { "get_Result", "GetAwaiter", "AsTask", "Preserve" })
            Dump(core, vt.GetMethod(name, flags)!);
        Dump(core, typeof(ValueTaskAwaiter<>).GetMethod("GetResult", flags)!);
        Dump(core, typeof(TaskAwaiter).GetMethod("ValidateEnd", flags)!);
        Dump(core, typeof(Task<>).GetMethod("get_ResultOnSuccess", flags)!);
    }
}
