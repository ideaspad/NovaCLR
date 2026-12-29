using System;
using System.Buffers.Binary;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

internal static class Program
{
    private static readonly int[] Values =
    {
        int.MinValue, int.MinValue + 1, -65536, -46341, -46340, -32769, -32768, -32767,
        -257, -256, -129, -128, -127, -2, -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 126, 127, 128,
        254, 255, 256, 32766, 32767, 32768, 46340, 46341, 65534, 65535, 65536,
        0x40000000, int.MaxValue - 1, int.MaxValue
    };

    private static byte[] Body(MethodInfo method) => method.GetMethodBody().GetILAsByteArray();

    // Reject compiler drift instead of searching for opcode bytes inside operands.
    private static int VerifyShape(MethodInfo method, bool identity)
    {
        var il = Body(method);
        if (method.Name == "Dispatch")
        {
            if (il.Length < 39 || il[0] != 2 || il[1] != 0x45 ||
                BinaryPrimitives.ReadUInt32LittleEndian(il.AsSpan(2)) != 8 ||
                !il.AsSpan(10, 4).SequenceEqual(il.AsSpan(30, 4)))
                throw new InvalidDataException("Expected an eight-way switch with a shared target");
            return 1;
        }
        int opcode = method.Name switch
        {
            "Add" or "AddShort" => 0xd6, "AddUn" => 0xd7,
            "Mul" => 0xd8, "MulUn" => 0xd9, "Sub" => 0xda, "SubUn" => 0xdb,
            "I1" => 0x67, "I2" => 0x68, "U1" => 0xd2, "U2" => 0xd1,
            "CheckedI1" => 0xb3, "CheckedU1" => 0xb4,
            "CheckedI2" => 0xb5, "CheckedU2" => 0xb6,
            "CheckedU4" => identity ? 0xb7 : 0xb8,
            "CheckedI1Un" => 0x82, "CheckedI2Un" => 0x83,
            "CheckedI4Un" => identity ? 0x88 : 0x84,
            "CheckedU1Un" => 0x86, "CheckedU2Un" => 0x87,
            _ => throw new InvalidDataException(method.Name)
        };
        int offset = method.GetParameters().Length;
        bool twoSteps = method.Name == "AddShort";
        if (il.Length != offset + (twoSteps ? 3 : 2) || il[0] != 2 ||
            (offset == 2 && il[1] != 3) || il[offset] != opcode || il[^1] != 0x2a ||
            (twoSteps && il[offset + 1] != 0xb5))
            throw new InvalidDataException($"{method.Name}: {Convert.ToHexString(il)}");
        return offset;
    }

    private static void WriteCases(Type type, string file, bool identity)
    {
        using var output = new StreamWriter(file);
        int rows = 0, overflows = 0, methods = 0;
        foreach (var method in type.GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            if (identity && method.Name is not ("CheckedU4" or "CheckedI4Un"))
                continue;
            int offset = VerifyShape(method, identity);
            int arity = method.GetParameters().Length;
            var unary = arity == 1 ? method.CreateDelegate<Func<int, int>>() : null;
            var binary = arity == 2 ? method.CreateDelegate<Func<int, int, int>>() : null;
            int failures = 0;
            foreach (int x in Values)
            {
                for (int i = 0; i < (arity == 1 ? 1 : Values.Length); ++i)
                {
                    int y = arity == 1 ? 0 : Values[i];
                    int result = 0, failure = -1;
                    try
                    {
                        result = arity == 1 ? unary(x) : binary(x, y);
                    }
                    catch (OverflowException)
                    {
                        failure = offset;
                        // The JIT need not preserve precise IL offsets. A widened
                        // sum identifies which of the two checked operations failed.
                        if (method.Name == "AddShort" && (long)x + y is >= int.MinValue and <= int.MaxValue)
                            ++failure;
                        ++failures;
                    }
                    if (identity && (result != x || failure >= 0))
                        throw new InvalidDataException("Identity conversion changed the input");
                    output.WriteLine($"{method.Name} {arity} {x} {y} {result} {failure}");
                    ++rows;
                }
            }
            bool checkedMethod = arity == 2 || method.Name.StartsWith("Checked", StringComparison.Ordinal);
            if ((failures > 0) != (!identity && checkedMethod))
                throw new InvalidDataException($"Unexpected overflow coverage: {method.Name}");
            overflows += failures;
            ++methods;
        }
        if (methods != (identity ? 2 : 22))
            throw new InvalidDataException("Method count changed");
        Console.WriteLine($"methods={methods} rows={rows} overflows={overflows}");
    }

    // Roslyn elides int->int and uint->uint. Change only the one-byte opcode
    // in two verified tiny bodies, keeping the original DLL untouched.
    private static Type IdentityVariant()
    {
        var original = typeof(IntegerCases);
        byte[] bytes = File.ReadAllBytes(original.Assembly.Location);
        using var pe = new PEReader(new MemoryStream(bytes));
        var reader = pe.GetMetadataReader();
        foreach (string name in new[] { "CheckedU4", "CheckedI4Un" })
        {
            var method = original.GetMethod(name);
            int offset = VerifyShape(method, false);
            var handle = (MethodDefinitionHandle)MetadataTokens.Handle(method.MetadataToken);
            int rva = reader.GetMethodDefinition(handle).RelativeVirtualAddress;
            var section = pe.PEHeaders.SectionHeaders[pe.PEHeaders.GetContainingSectionIndex(rva)];
            int header = section.PointerToRawData + rva - section.VirtualAddress;
            if ((bytes[header] & 3) != 2 || !bytes.AsSpan(header + 1, 3).SequenceEqual(Body(method)))
                throw new InvalidDataException("Expected a tiny conversion method");
            bytes[header + 1 + offset] = name == "CheckedU4" ? (byte)0xb7 : (byte)0x88;
        }
        File.WriteAllBytes("Identity.dll", bytes);
        return Assembly.Load(bytes).GetType("IntegerCases", true);
    }

    public static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        Console.WriteLine(Environment.Version);
        WriteCases(typeof(IntegerCases), "Integer.txt", false);
        WriteCases(IdentityVariant(), "Identity.txt", true);
    }
}
