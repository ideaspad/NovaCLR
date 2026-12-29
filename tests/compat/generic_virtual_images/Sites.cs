extern alias Twin;

using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Reflection.Emit;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using Transit;
using Other = Twin::Transit;

// This reader runs only under the reference runtime on the unmodified files.
internal static class Sites
{
    private static readonly Dictionary<short, OpCode> Ops = new();

    private static int Size(OperandType type) => type switch
    {
        OperandType.InlineNone => 0,
        OperandType.ShortInlineI or OperandType.ShortInlineBrTarget or OperandType.ShortInlineVar => 1,
        OperandType.InlineVar => 2,
        OperandType.InlineI8 or OperandType.InlineR => 8,
        OperandType.InlineSwitch => throw new InvalidOperationException("Unexpected switch"),
        _ => 4
    };

    private static string Describe(Type type)
    {
        if (type.IsGenericType)
            return type.Name + "<" + string.Join(",", Array.ConvertAll(type.GetGenericArguments(), Describe)) + ">";
        return type.Assembly.GetName().Name + "!" + type.Name;
    }

    static Sites()
    {
        foreach (var field in typeof(OpCodes).GetFields(BindingFlags.Public | BindingFlags.Static))
        {
            var op = (OpCode)field.GetValue(null)!;
            Ops[op.Value] = op;
        }
    }

    public static void Read(MethodInfo method)
    {
        string name = method.DeclaringType!.Name + "." + method.Name;
        byte[] il = method.GetMethodBody()!.GetILAsByteArray()!;
        Console.WriteLine($"BODY {name} {Convert.ToHexString(il)}");
        for (int pc = 0; pc < il.Length;)
        {
            int offset = pc;
            short code = il[pc++];
            if (code == 0xfe) code = unchecked((short)(0xfe00 | il[pc++]));
            var op = Ops[code];
            if (op.OperandType == OperandType.InlineMethod)
            {
                int token = BitConverter.ToInt32(il, pc);
                var target = method.Module.ResolveMethod(token)!;
                var owner = target.DeclaringType!;
                if (owner.Namespace == "Transit" && !target.IsConstructor)
                {
                    string image = owner.Assembly.GetName().Name!;
                    string args = target.IsGenericMethod
                        ? string.Join(",", Array.ConvertAll(target.GetGenericArguments(), Describe))
                        : "-";
                    Console.WriteLine($"SITE {name} {offset} {op.Name} {token:X8} " +
                        $"{image} {Describe(owner)} {target.Name} {target.MetadataToken:X8} {args}");
                }
            }
            pc += Size(op.OperandType);
        }
    }

    public static void Metadata()
    {
        if (typeof(Worker).MetadataToken != typeof(Other.Worker).MetadataToken ||
            typeof(Worker).Assembly == typeof(Other.Worker).Assembly)
            throw new InvalidOperationException("Expected separate assemblies with common type RIDs");
        Metadata(typeof(RouterApp).Assembly);
        Metadata(typeof(Worker).Assembly);
    }

    private static void Metadata(Assembly image)
    {
        using var stream = File.OpenRead(image.Location);
        using var pe = new PEReader(stream);
        var reader = pe.GetMetadataReader();
        int Position(TableIndex table, int row) =>
            pe.PEHeaders.MetadataStartOffset + reader.GetTableMetadataOffset(table) +
                (row - 1) * reader.GetTableRowSize(table);
        if (reader.GetTableRowSize(TableIndex.MethodSpec) != 4)
            throw new InvalidOperationException("Unexpected MethodSpec layout");
        if (image == typeof(RouterApp).Assembly)
        {
            for (int row = 1; row <= reader.GetTableRowCount(TableIndex.MethodSpec); ++row)
            {
                var handle = MetadataTokens.MethodSpecificationHandle(row);
                var spec = reader.GetMethodSpecification(handle);
                Console.WriteLine($"SPEC {MetadataTokens.GetToken(handle):X8} {Position(TableIndex.MethodSpec, row)} " +
                    $"{MetadataTokens.GetToken(spec.Method):X8} {Convert.ToHexString(reader.GetBlobBytes(spec.Signature))}");
            }
            return;
        }
        foreach (var handle in reader.MethodDefinitions)
        {
            var method = reader.GetMethodDefinition(handle);
            foreach (var p in method.GetGenericParameters())
            {
                var slot = reader.GetGenericParameter(p);
                var owner = reader.GetTypeDefinition(method.GetDeclaringType());
                int pos = Position(TableIndex.GenericParam, MetadataTokens.GetRowNumber(p));
                Console.WriteLine($"PARAM {reader.GetString(owner.Name)} {reader.GetString(method.Name)} " +
                    $"{MetadataTokens.GetToken(handle):X8} {pos + 2} {(int)slot.Attributes}");
            }
        }
    }
}
