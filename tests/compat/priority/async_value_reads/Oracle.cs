using System;
using System.IO;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Threading.Tasks;

static class Oracle
{
    static void Dump(StreamWriter output, MethodInfo method)
    {
        var body = method.GetMethodBody()!.GetILAsByteArray()!;
        output.WriteLine($"{method.Module.Name}\t{method.MetadataToken:X8}\t" +
                         $"{method.DeclaringType!.FullName}::{method.Name}\t{Convert.ToHexString(body)}");
    }

    static void Main()
    {
        Console.WriteLine(Environment.Version);
        foreach (var test in new Func<int, int>[] { Reads.Inline, Reads.Queue, Reads.Fault, Reads.Canceled,
                                                    Reads.Pool })
        {
            Console.Write($"Reads\t{test.Method.Name}");
            foreach (var x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + test(x));
            Console.WriteLine();
        }
        using var methods = new StreamWriter("methods.tsv");
        const BindingFlags flags = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly |
                                   BindingFlags.Instance | BindingFlags.Static;
        foreach (var method in typeof(Reads).GetMethods(flags))
        {
            Dump(methods, method);
            var machine = method.GetCustomAttribute<AsyncStateMachineAttribute>()?.StateMachineType;
            if (machine != null) Dump(methods, machine.GetMethod("MoveNext", flags)!);
        }
        using var core = new StreamWriter("core.tsv");
        foreach (var owner in new[] { typeof(ValueTask<>), typeof(ValueTaskAwaiter<>), typeof(Task),
                                      typeof(Task<>), typeof(TaskAwaiter) })
        {
            foreach (var m in owner.GetMethods(flags))
            {
                if (owner == typeof(ValueTask<>) &&
                    m.Name is "GetAwaiter" or "get_IsCompleted" or "get_IsCompletedSuccessfully" or
                              "get_IsFaulted" or "get_IsCanceled" or "get_Result" ||
                    owner == typeof(ValueTaskAwaiter<>) && m.Name is "get_IsCompleted" or "GetResult" ||
                    owner == typeof(Task) &&
                    m.Name is "get_IsCompleted" or "IsCompletedMethod" or "get_IsCompletedSuccessfully" or
                              "get_IsCanceled" or "get_IsFaulted" or "get_IsWaitNotificationEnabledOrNotRanToCompletion" ||
                    owner == typeof(Task<>) && m.Name == "get_ResultOnSuccess" ||
                    owner == typeof(TaskAwaiter) && m.Name == "ValidateEnd")
                    Dump(core, m);
            }
        }
    }
}
