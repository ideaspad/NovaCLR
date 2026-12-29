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
        var bytes = method.GetMethodBody()!.GetILAsByteArray()!;
        Console.WriteLine($"{method.Name} {Convert.ToHexString(bytes)}");
        for (int pc = 0; pc < bytes.Length;)
        {
            int start = pc;
            short code = bytes[pc++];
            if (code == 0xfe)
                code = unchecked((short)(0xfe00 | bytes[pc++]));
            var opcode = Opcodes[code];
            // Alias takes the address of element zero first. Only the second
            // ldelema can fault, so keep the last occurrence in this fixture.
            offsets[opcode.Name!] = start;
            pc += opcode.OperandType switch
            {
                OperandType.InlineNone => 0,
                OperandType.ShortInlineVar or OperandType.ShortInlineI => 1,
                OperandType.InlineType or OperandType.InlineMethod or OperandType.InlineI => 4,
                _ => throw new InvalidDataException($"Review {method.Name} opcode {opcode}")
            };
            if (pc > bytes.Length)
                throw new InvalidDataException("Truncated IL");
        }
        return offsets;
    }

    private static IEnumerable<(int, int, int)> Inputs(string method)
    {
        int[] values = [int.MinValue, -1, 0, 1, 7, 0x12345678, int.MaxValue];
        switch (method)
        {
            case "Length":
                foreach (int length in new[] {0, 1, 2, 17, 255, -1})
                    yield return (length, 0, 0);
                break;
            case "Read":
            case "Store":
            case "Element":
                foreach (int length in new[] {0, 1, 2, 17})
                {
                    foreach (int index in new[] {int.MinValue, -1, 0, length - 1, length, int.MaxValue}.Distinct())
                    {
                        if (method == "Read")
                            yield return (length, index, 0);
                        else
                            foreach (int value in values)
                                yield return (length, index, value);
                    }
                }
                break;
            case "Local":
                foreach (int value in values)
                    foreach (int delta in values)
                        yield return (value, delta, 0);
                break;
            case "Alias":
                foreach (int index in new[] {-1, 0, 1, 2})
                    foreach (int value in values)
                        yield return (index, value, 0);
                break;
            case "NullLength":
                yield return (0, 0, 0);
                break;
            case "NullRead":
            case "NullAddress":
            case "NullStore":
                foreach (int index in values)
                    yield return (index, -17, 0);
                break;
            default:
                throw new InvalidDataException(method);
        }
    }

    private static string FaultOpcode(string name) => name switch
    {
        "Length" => "newarr",
        "Read" or "NullRead" => "ldelem.i4",
        "Store" or "NullStore" => "stelem.i4",
        "Element" or "Alias" or "NullAddress" => "ldelema",
        "NullLength" => "ldlen",
        _ => throw new InvalidDataException($"Unexpected exception in {name}")
    };

    public static void Main(string[] args)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        var methods = typeof(VectorProbe).GetMethods(
            BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static | BindingFlags.DeclaredOnly);
        var bodies = methods.ToDictionary(m => m.Name, Inspect);
        foreach (string opcode in new[] {"newarr", "ldlen", "conv.i4", "ldelem.i4", "stelem.i4",
                                        "ldelema", "ldloca.s", "ldind.i4", "stind.i4", "ldnull"})
        {
            if (!bodies.Values.Any(body => body.ContainsKey(opcode)))
                throw new InvalidDataException($"Missing opcode {opcode}");
        }
        using var output = new StreamWriter(args[0], false, Encoding.ASCII);
        int rows = 0;
        var faults = new Dictionary<string, int>();
        foreach (var method in methods.Where(m => m.IsPublic))
        {
            int count = method.GetParameters().Length;
            foreach (var (x, y, z) in Inputs(method.Name))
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
                       OverflowException or IndexOutOfRangeException or NullReferenceException)
                {
                    outcome = error.InnerException.GetType().FullName!;
                    faults[outcome] = faults.GetValueOrDefault(outcome) + 1;
                    offset = $"IL_{bodies[method.Name][FaultOpcode(method.Name)]:X4}";
                }
                output.WriteLine($"{method.Name} {count} {x} {y} {z} {outcome} {result} {offset}");
                ++rows;
            }
        }
        foreach (var (type, count) in faults)
            Console.WriteLine($"{type} {count}");
        Console.WriteLine($"Microsoft .NET {Environment.Version} vectors {rows} rows");
    }
}
