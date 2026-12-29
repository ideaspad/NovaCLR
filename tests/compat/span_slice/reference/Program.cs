using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Emit;
using System.Text;

internal static class Program
{
    // Decode only the operand shapes used by this corpus. Never infer a
    // fault site by searching the raw body, which also contains metadata tokens.
    private static readonly Dictionary<short, OpCode> Opcodes = typeof(OpCodes)
        .GetFields(BindingFlags.Static | BindingFlags.Public)
        .Select(f => (OpCode)f.GetValue(null)!).ToDictionary(op => op.Value);

    private static Dictionary<string, int> Inspect(MethodInfo method)
    {
        var offsets = new Dictionary<string, int>();
        var expectedType = method.Name.StartsWith("ReadOnly", StringComparison.Ordinal)
            ? typeof(ReadOnlySpan<int>) : typeof(Span<int>);
        var bytes = method.GetMethodBody()!.GetILAsByteArray()!;
        Console.WriteLine($"{method.Name} {Convert.ToHexString(bytes)}");
        for (int pc = 0; pc < bytes.Length;)
        {
            int start = pc;
            short code = bytes[pc++];
            if (code == 0xfe)
                code = unchecked((short)(0xfe00 | bytes[pc++]));
            var opcode = Opcodes[code];
            if (opcode.OperandType == OperandType.InlineMethod)
            {
                int token = BitConverter.ToInt32(bytes, pc);
                var target = method.Module.ResolveMethod(token)!;
                if (opcode != OpCodes.Call || target.DeclaringType != expectedType)
                    throw new InvalidDataException($"Review {method.Name} call to {target}");
                string member = $"{target.Name}/{target.GetParameters().Length}";
                // In Window the first Slice has constant, valid bounds.
                // The second call is the only one with variable inputs.
                offsets[member] = start;
                Console.WriteLine($"  IL_{start:X4} {opcode.Name} {target.DeclaringType} {member} " +
                    Convert.ToHexString(method.Module.ResolveSignature(token)));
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
        return offsets;
    }

    private static string Case(string name) =>
        name.StartsWith("ReadOnly", StringComparison.Ordinal) ? name[8..] : name;

    private static IEnumerable<(int, int)> Inputs(string name)
    {
        int[] bounds = [int.MinValue, -1, 0, 1, 2, 3, 4, 5, 6, 7, int.MaxValue];
        switch (Case(name))
        {
            case "Tail":
            case "Null":
            case "Empty":
                foreach (int start in bounds)
                    yield return (start, 0);
                break;
            case "Window":
            case "Range":
            case "NullRange":
                foreach (int start in bounds)
                    foreach (int length in bounds)
                        yield return (start, length);
                break;
            case "Alias":
                foreach (int index in new[] {int.MinValue, -1, 0, 1, 2, int.MaxValue})
                    foreach (int value in new[] {int.MinValue, -1, 0, 1, 0x12345678, int.MaxValue})
                        yield return (index, value);
                break;
            default:
                throw new InvalidDataException(name);
        }
    }

    private static string FaultMember(string name) => Case(name) switch
    {
        "Tail" or "Null" or "Empty" => "Slice/1",
        "Window" => "Slice/2",
        "Range" or "NullRange" => ".ctor/3",
        "Alias" => "get_Item/1",
        _ => throw new InvalidDataException(name)
    };

    public static void Main(string[] args)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        var methods = typeof(SliceProbe).GetMethods(
            BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static | BindingFlags.DeclaredOnly);
        var bodies = methods.ToDictionary(m => m.Name, Inspect);
        foreach (string prefix in new[] {"", "ReadOnly"})
        {
            foreach (string required in new[] {".ctor/1", ".ctor/3", "Slice/1", "Slice/2",
                                               "get_Length/0", "get_IsEmpty/0", "get_Item/1"})
            {
                if (!methods.Any(m => m.Name.StartsWith("ReadOnly", StringComparison.Ordinal) ==
                                     (prefix.Length > 0) && bodies[m.Name].ContainsKey(required)))
                    throw new InvalidDataException($"Missing {prefix}Span member {required}");
            }
        }
        using var output = new StreamWriter(args[0], false, Encoding.ASCII);
        int rows = 0;
        var faults = new Dictionary<string, int>();
        foreach (var method in methods.Where(m => m.IsPublic))
        {
            int count = method.GetParameters().Length;
            foreach (var (x, y) in Inputs(method.Name))
            {
                object[] inputs = [x, y];
                string outcome = "OK";
                string offset = "-";
                int result = 0;
                try
                {
                    result = (int)method.Invoke(null, inputs[..count])!;
                }
                catch (TargetInvocationException error) when (error.InnerException is
                       ArgumentOutOfRangeException or IndexOutOfRangeException)
                {
                    outcome = error.InnerException.GetType().FullName!;
                    faults[outcome] = faults.GetValueOrDefault(outcome) + 1;
                    offset = $"IL_{bodies[method.Name][FaultMember(method.Name)]:X4}";
                }
                output.WriteLine($"{method.Name} {count} {x} {y} {outcome} {result} {offset}");
                ++rows;
            }
        }
        foreach (var (type, count) in faults)
            Console.WriteLine($"{type} {count}");
        Console.WriteLine($"Microsoft .NET {Environment.Version} span_slice {rows} rows");
    }
}
