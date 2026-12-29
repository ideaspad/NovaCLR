using System;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.CompilerServices;
using System.Threading.Tasks;

static class Oracle
{
    static void Dump(StreamWriter methods, MethodBase method)
    {
        var body = method.GetMethodBody()!;
        var local = body.LocalSignatureMetadataToken;
        var signature = method.Module.ResolveSignature(method.MetadataToken);
        var locals = local == 0 ? Array.Empty<byte>() : method.Module.ResolveSignature(local);
        methods.WriteLine($"{method.MetadataToken:X8}\t{method.DeclaringType!.FullName}::{method.Name}\t" +
                          $"{Convert.ToHexString(body.GetILAsByteArray()!)}\t{Convert.ToHexString(signature)}\t" +
                          Convert.ToHexString(locals));
    }

    static void Main()
    {
        Console.WriteLine(Environment.Version);
        foreach (var test in new Func<int, int>[] {
            GenericAsync.I32, GenericAsync.I64, GenericAsync.Both, GenericAsync.Value,
            GenericAsync.Fault, GenericAsync.ClosedInput, GenericAsync.Rethrow,
            GenericAsync.Start, GenericAsync.Complete, GenericAsync.Release, GenericAsync.Recall,
            GenericAsync.Cancel, GenericAsync.PostFault, GenericAsync.RecallFault })
        {
            Console.Write($"GenericAsync\t{test.Method.Name}");
            foreach (var x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + test(x));
            Console.WriteLine();
        }
        using var methods = new StreamWriter("methods.tsv");
        using var fields = new StreamWriter("fields.tsv");
        const BindingFlags flags = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly |
                                   BindingFlags.Instance | BindingFlags.Static;
        var module = typeof(GenericAsync).Module;
        foreach (var method in typeof(GenericAsync).GetMethods(flags))
        {
            Dump(methods, method);
            var machine = method.GetCustomAttribute<AsyncStateMachineAttribute>()?.StateMachineType;
            if (machine == null) continue;
            Dump(methods, machine.GetMethod("MoveNext", flags)!);
            foreach (var field in machine.GetFields(flags))
                fields.WriteLine($"{method.Name}\t{machine.MetadataToken:X8}\t{field.Name}\t{field.MetadataToken:X8}\t" +
                                 Convert.ToHexString(module.ResolveSignature(field.MetadataToken)));
        }
        using var specs = new StreamWriter("specs.tsv");
        using var file = File.OpenRead(module.FullyQualifiedName);
        using var pe = new PEReader(file);
        var metadata = pe.GetMetadataReader();
        foreach (var table in new[] { TableIndex.MemberRef, TableIndex.MethodSpec })
        {
            int count = metadata.GetTableRowCount(table);
            for (int row = 1; row <= count; row++)
            {
                int token = (int)table << 24 | row;
                var signature = table == TableIndex.MethodSpec
                    ? metadata.GetBlobBytes(metadata.GetMethodSpecification(
                        MetadataTokens.MethodSpecificationHandle(row)).Signature)
                    : module.ResolveSignature(token);
                // Distinguish a type parameter from a method parameter even for the same field.
                MemberInfo info = module.ResolveMember(token, new[] { typeof(long) }, new[] { typeof(int) })!;
                specs.WriteLine($"{token:X8}\t{Convert.ToHexString(signature)}\t{info.DeclaringType}\t{info.Name}");
            }
        }
        using var core = new StreamWriter("core.tsv");
        Dump(core, typeof(ValueTask<>).GetMethod("GetAwaiter", flags)!);
        Dump(core, typeof(ValueTaskAwaiter<>).GetMethod("GetResult", flags)!);
        Dump(core, typeof(ValueTask<>).GetMethod("get_Result", flags)!);
        Dump(core, typeof(TaskAwaiter).GetMethod("ValidateEnd", flags)!);
        Dump(core, typeof(Task<>).GetMethod("get_ResultOnSuccess", flags)!);
    }
}
