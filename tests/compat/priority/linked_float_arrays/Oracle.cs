using System;
using System.IO;
using System.Reflection;
using System.Reflection.Emit;

public static class Oracle
{
    private static OpCode[] Instructions()
    {
        var table = new OpCode[512];
        foreach (var field in typeof(OpCodes).GetFields(BindingFlags.Public | BindingFlags.Static))
        {
            if (field.GetValue(null) is OpCode code)
                table[code.Size == 1 ? code.Value : 256 + (byte)code.Value] = code;
        }
        return table;
    }

    private static int OperandLength(OpCode op) => op.OperandType switch
    {
        OperandType.InlineNone => 0,
        OperandType.ShortInlineI or OperandType.ShortInlineBrTarget or OperandType.ShortInlineVar => 1,
        OperandType.InlineVar => 2,
        OperandType.InlineI or OperandType.InlineBrTarget or OperandType.ShortInlineR or
            OperandType.InlineType or OperandType.InlineMethod or OperandType.InlineField => 4,
        OperandType.InlineI8 or OperandType.InlineR => 8,
        _ => throw new InvalidOperationException(op.Name)
    };

    // Decode actual IL operands, including the addresses that have no dispatch event.
    private static string Site(MethodInfo method, OpCode[] table, TextWriter roots)
    {
        var body = method.GetMethodBody();
        var bytes = body.GetILAsByteArray();
        bool root = method.Name == nameof(ArrayCases.ArrayRoots);
        if (root && body.LocalVariables.Count != 0) throw new InvalidOperationException("extra root local");
        string site = "";
        for (int i = 0; i < bytes.Length;)
        {
            int offset = i;
            int index = bytes[i++];
            if (index == 0xFE) index = 256 + bytes[i++];
            var op = table[index];
            if (op.Size == 0) throw new InvalidOperationException("unknown opcode");
            int p = i;
            i += OperandLength(op);
            if (root && op == OpCodes.Ldelema)
            {
                var element = method.Module.ResolveType(BitConverter.ToInt32(bytes, p));
                roots.WriteLine($"ldelema\tIL_{offset:X4}\t{element.FullName}");
            }
            if (op == OpCodes.Div && method.Name == nameof(ArrayKernel.WriteThenDivide))
            {
                if (site.Length != 0) throw new InvalidOperationException("multiple div sites");
                site = $"IL_{offset:X4}\t00000000\t-";
            }
            if (op != OpCodes.Call) continue;
            int token = BitConverter.ToInt32(bytes, p);
            var target = method.Module.ResolveMethod(token);
            if (root || target.DeclaringType == typeof(GC))
                roots.WriteLine($"{target.DeclaringType.Name}::{target.Name}\tIL_{offset:X4}\t{token:X8}");
            if (target.DeclaringType != typeof(ArrayKernel)) continue;
            if (!target.IsStatic || site.Length != 0) throw new InvalidOperationException(method.Name);
            site = $"IL_{offset:X4}\t{token:X8}\t{target.Name}";
        }
        return site.Length == 0 ? "-\t-\t-" : site;
    }

    public static void Main()
    {
        var instructions = Instructions();
        using var roots = new StreamWriter("roots.tsv");
        using var sites = new StreamWriter("sites.tsv");
        const BindingFlags All = BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic;
        foreach (var type in new[] { typeof(ArrayCases), typeof(ArrayKernel) })
        {
            foreach (var method in type.GetMethods(All))
            {
                sites.WriteLine($"{type.Name}::{method.Name}\t{method.MetadataToken:X8}\t{Site(method, instructions, roots)}");
                if (type != typeof(ArrayCases) || !method.IsPublic) continue;
                var run = method.CreateDelegate<Func<int, int>>();
                Console.Write($"{type.Name}\t{method.Name}");
                foreach (var x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                    Console.Write($"\t{run(x)}");
                Console.WriteLine();
            }
        }
    }
}
