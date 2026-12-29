extern alias Twin;

using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Reflection.Emit;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using Wire;
using Other = Twin::Wire;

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

    private static void Read(MethodInfo method)
    {
        byte[] il = method.GetMethodBody()!.GetILAsByteArray()!;
        Console.WriteLine($"BODY {method.Name} {Convert.ToHexString(il)}");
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
                if (owner.IsGenericType && owner.IsInterface)
                {
                    string image = owner.Assembly.GetName().Name!;
                    Console.WriteLine($"SITE {method.Name} {offset} {op.Name} {token:X8} " +
                        $"{image} {Describe(owner)} {target.Name} {target.MetadataToken:X8}");
                }
            }
            pc += Size(op.OperandType);
        }
    }

    private static void Metadata()
    {
        using var stream = File.OpenRead(typeof(TextSource).Assembly.Location);
        using var pe = new PEReader(stream);
        var reader = pe.GetMetadataReader();
        int Position(TableIndex table, int row) =>
            pe.PEHeaders.MetadataStartOffset + reader.GetTableMetadataOffset(table) +
                (row - 1) * reader.GetTableRowSize(table);
        foreach (var handle in reader.TypeDefinitions)
        {
            var definition = reader.GetTypeDefinition(handle);
            string name = reader.GetString(definition.Name);
            foreach (var arg in definition.GetGenericParameters())
            {
                var slot = reader.GetGenericParameter(arg);
                int pos = Position(TableIndex.GenericParam, MetadataTokens.GetRowNumber(arg));
                Console.WriteLine($"VAR {name} {slot.Index} {(int)slot.Attributes} {pos + 2}");
            }
            foreach (var body in definition.GetMethodImplementations())
            {
                var implementation = reader.GetMethodImplementation(body);
                int size = reader.GetTableRowSize(TableIndex.MethodImpl);
                if (size != 6 || implementation.MethodBody.Kind != HandleKind.MethodDefinition ||
                    implementation.MethodDeclaration.Kind != HandleKind.MemberReference)
                    throw new InvalidOperationException("Unexpected MethodImpl encoding");
                int pos = Position(TableIndex.MethodImpl, MetadataTokens.GetRowNumber(body));
                Console.WriteLine($"IMPL {name} {pos} {MetadataTokens.GetToken(implementation.MethodBody):X8} " +
                    $"{MetadataTokens.GetToken(implementation.MethodDeclaration):X8}");
            }
        }
    }

    public static void Show()
    {
        var first = typeof(ISource<object>).GetMethod("Sample")!;
        var second = typeof(Other.ISource<object>).GetMethod("Sample")!;
        if (first.MetadataToken != second.MetadataToken || first.Module == second.Module ||
            typeof(Parent).MetadataToken != typeof(Other.Parent).MetadataToken)
            throw new InvalidOperationException("Expected same RID in different images");
        foreach (var field in typeof(OpCodes).GetFields(BindingFlags.Public | BindingFlags.Static))
        {
            var op = (OpCode)field.GetValue(null)!;
            Ops[op.Value] = op;
        }
        foreach (var method in typeof(VarianceApp).GetMethods(BindingFlags.Public | BindingFlags.Static))
            if (method.ReturnType == typeof(int)) Read(method);
        Metadata();
    }
}
