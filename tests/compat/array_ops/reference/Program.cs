using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Emit;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Text;

internal static class Program
{
    // Decode only the operand shapes used by this corpus. Never infer a
    // fault site by searching the raw body, which also contains metadata tokens.
    private static readonly Dictionary<short, OpCode> Opcodes = typeof(OpCodes)
        .GetFields(BindingFlags.Static | BindingFlags.Public)
        .Select(f => (OpCode)f.GetValue(null)!).ToDictionary(op => op.Value);

    private static int Inspect(MethodInfo method, MetadataReader metadata)
    {
        var bytes = method.GetMethodBody()!.GetILAsByteArray()!;
        Console.WriteLine($"{method.Name} {Convert.ToHexString(bytes)}");
        int offset = -1;
        for (int pc = 0; pc < bytes.Length;)
        {
            int start = pc;
            short code = bytes[pc++];
            if (code == 0xfe)
                code = unchecked((short)(0xfe00 | bytes[pc++]));
            var opcode = Opcodes[code];
            if (opcode == OpCodes.Call)
            {
                int token = BitConverter.ToInt32(bytes, pc);
                var target = method.Module.ResolveMethod(token)!;
                if (target.DeclaringType == typeof(Array))
                {
                    if (offset != -1 || target.Name is not ("Copy" or "Clear" or "Reverse" or
                                                             "Empty" or "Fill" or "IndexOf" or "LastIndexOf"))
                        throw new InvalidDataException(method.Name);
                    if (target.Name is not ("Copy" or "Clear"))
                    {
                        bool generic = !method.Name.StartsWith("ReverseArray", StringComparison.Ordinal);
                        if (target.IsGenericMethod != generic ||
                            (generic && target.GetGenericArguments().Single() != typeof(int)))
                            throw new InvalidDataException($"Unexpected overload in {method.Name}");
                    }
                    if (target.IsGenericMethod)
                    {
                        var spec = metadata.GetMethodSpecification((MethodSpecificationHandle)
                            MetadataTokens.EntityHandle(token));
                        Console.WriteLine("  MethodSpec " + Convert.ToHexString(metadata.GetBlobBytes(spec.Signature)));
                        token = MetadataTokens.GetToken(spec.Method);
                    }
                    offset = start;
                    Console.WriteLine($"  IL_{offset:X4} {target} " +
                        Convert.ToHexString(method.Module.ResolveSignature(token)));
                }
            }
            pc += opcode.OperandType switch
            {
                OperandType.InlineNone => 0,
                OperandType.ShortInlineVar or OperandType.ShortInlineI or OperandType.ShortInlineBrTarget => 1,
                OperandType.InlineType or OperandType.InlineMethod or OperandType.InlineI => 4,
                _ => throw new InvalidDataException($"Review {method.Name} opcode {opcode}")
            };
            if (pc > bytes.Length)
                throw new InvalidDataException("Truncated IL");
        }
        if (offset < 0)
            throw new InvalidDataException($"Missing Array call in {method.Name}");
        return offset;
    }

    private static IEnumerable<(int, int, int)> Inputs(int count)
    {
        int[] values = [int.MinValue, -1, 0, 1, 2, 3, 4, 5, 6, int.MaxValue];
        foreach (int x in count >= 1 ? values : new int[1])
            foreach (int y in count >= 2 ? values : new int[1])
                foreach (int z in count >= 3 ? values : new int[1])
                    yield return (x, y, z);
    }

    public static void Main(string[] args)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        var methods = typeof(ArrayProbe).GetMethods(
            BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly);
        using var pe = new PEReader(File.OpenRead(typeof(ArrayProbe).Assembly.Location));
        var metadata = pe.GetMetadataReader();
        var bodies = methods.ToDictionary(m => m.Name, m => Inspect(m, metadata));
        using var output = new StreamWriter(args[0], false, Encoding.ASCII);
        int rows = 0;
        var faults = new Dictionary<string, int>();
        foreach (var method in methods)
        {
            int count = method.GetParameters().Length;
            foreach (var (x, y, z) in Inputs(count))
            {
                object[] inputs = [x, y, z];
                string outcome = "OK";
                string offset = "-";
                int result = 0;
                try
                {
                    result = (int)method.Invoke(null, inputs[..count])!;
                }
                catch (TargetInvocationException error) when (error.InnerException is
                       ArgumentException or IndexOutOfRangeException or NullReferenceException)
                {
                    outcome = error.InnerException.GetType().FullName!;
                    faults[outcome] = faults.GetValueOrDefault(outcome) + 1;
                    offset = $"IL_{bodies[method.Name]:X4}";
                }
                output.WriteLine($"{method.Name} {count} {x} {y} {z} {outcome} {result} {offset}");
                ++rows;
            }
        }
        foreach (var (type, count) in faults)
            Console.WriteLine($"{type} {count}");
        Console.WriteLine($"Microsoft .NET {Environment.Version} array_ops {rows} rows");
    }
}
