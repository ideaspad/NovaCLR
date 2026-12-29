using System;
using System.IO;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Security.Cryptography;
using System.Threading.Tasks;

static class Oracle
{
    static void Row(Func<int, int> fn)
    {
        Console.Write("Wrapped\t" + fn.Method.Name);
        foreach (int x in new int[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + fn(x));
        Console.WriteLine();
    }

    static void Round(params Func<int, int>[] operations)
    {
        Row(Wrapped.Begin);
        Row(Wrapped.Poll);
        foreach (var fn in operations)
        {
            Row(fn);
            Row(Wrapped.Poll);
        }
        Row(Wrapped.Read);
        Row(Wrapped.Poll);
        Row(Wrapped.Read);
    }

    static void Main()
    {
        Console.WriteLine(Environment.Version);
        Row(Wrapped.Null);
        Row(Wrapped.Local);
        Row(Wrapped.Integer);
        Round(Wrapped.Signal, Wrapped.Release);
        Round(Wrapped.Release, Wrapped.No);
        Round(Wrapped.Fail);
        Round(Wrapped.Cancel);
        Round(Wrapped.No, Wrapped.Release);

        using var bodies = new StreamWriter("methods.tsv");
        using var fields = new StreamWriter("fields.tsv");
        const BindingFlags flags = BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic |
                                   BindingFlags.DeclaredOnly;
        foreach (var fn in typeof(Wrapped).GetMethods(flags))
        {
            var type = fn.GetCustomAttribute<AsyncStateMachineAttribute>()?.StateMachineType;
            var m = type?.GetMethod("MoveNext", BindingFlags.Instance | BindingFlags.NonPublic) ?? fn;
            bodies.WriteLine($"{fn.Name}\t{m.MetadataToken:X8}\t" +
                             Convert.ToHexString(m.GetMethodBody()!.GetILAsByteArray()!));
            if (type == null) continue;
            foreach (var field in type.GetFields(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic))
                fields.WriteLine($"{fn.Name}\t{field.Name}\t{field.MetadataToken:X8}\t" +
                                 Convert.ToHexString(field.Module.ResolveSignature(field.MetadataToken)));
        }
        using var framework = new StreamWriter("framework.tsv");
        var vt = typeof(ValueTask<bool>);
        foreach (var fn in new MethodBase[] {
            vt.GetConstructor(new[] { typeof(Task<bool>) }),
            vt.GetMethod("GetAwaiter"),
            typeof(ValueTaskAwaiter<bool>).GetConstructor(BindingFlags.NonPublic | BindingFlags.Instance,
                null, new[] { vt.MakeByRefType() }, null),
            vt.GetMethod("AsTask"), vt.GetProperty("IsCompleted").GetMethod,
            vt.GetProperty("Result").GetMethod, typeof(ValueTaskAwaiter<bool>).GetMethod("GetResult") })
        {
            byte[] il = fn.GetMethodBody()!.GetILAsByteArray()!;
            framework.WriteLine($"{fn.Module.Name}\t{fn.Module.ModuleVersionId}\t{fn.MetadataToken:X8}\t" +
                                $"{fn.Name}\t{il.Length}\t{Convert.ToHexString(SHA256.HashData(il))}\t" +
                                Convert.ToHexString(il));
        }
    }
}
