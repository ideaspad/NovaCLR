using System;
using System.Buffers.Binary;
using System.Globalization;
using System.IO;
using System.Reflection;

internal static class Program
{
    private static void Verify(Type owner, string name, int offset, byte opcode, MemberInfo target)
    {
        var il = owner.GetMethod(name).GetMethodBody().GetILAsByteArray().AsSpan(offset);
        if (il[0] != opcode || BinaryPrimitives.ReadInt32LittleEndian(il[1..]) != target.MetadataToken)
            throw new InvalidDataException($"{owner.Name}.{name} changed at IL_{offset:X4}");
    }

    private static void CheckShape()
    {
        Type cases = typeof(StructCases), value = typeof(Counter), contract = typeof(ICounter);
        Verify(cases, "Shared", 9, 0x8c, value);
        Verify(cases, "Shared", 19, 0x6f, contract.GetMethod("Step"));
        Verify(cases, "Shared", 26, 0x6f, contract.GetMethod("Add"));
        Verify(contract, "Step", 2, 0x6f, contract.GetMethod("Add"));
        Verify(contract, "Step", 9, 0x6f, contract.GetMethod("Add"));
        Verify(contract, "Step", 15, 0x6f, contract.GetMethod("Read"));
        Verify(cases, "Independent", 7, 0x8c, value);
        Verify(cases, "Independent", 13, 0x8c, value);
        Verify(cases, "Copy", 21, 0xa5, value);
        Verify(cases, "Mask", 1, 0x75, contract);
        Verify(cases, "Mask", 10, 0x75, typeof(Reference));
        Verify(cases, "Mask", 23, 0x75, value);
        Verify(typeof(InterfaceCast), "Unpack", 1, 0x74, contract);
        Verify(typeof(ClassCast), "Unpack", 1, 0x74, typeof(Reference));
        Verify(typeof(ValueCast), "Unpack", 1, 0x79, value);
        Verify(typeof(ValueCast), "Unpack", 6, 0x7b, value.GetField("Value"));
    }

    private static void Trace(string file, Func<int, int>[] methods, int invalidCount, int nullCount)
    {
        int[] inputs = { 7, 3, -1, int.MinValue, 0, 1, 2, 0, 17, 1024, int.MaxValue, 5 };
        int invalid = 0, nulls = 0;
        using var rows = new StreamWriter(file);
        foreach (var method in methods)
        {
            string name = method.Method.Name;
            rows.WriteLine(name);
            foreach (int x in inputs)
            {
                int value = 0;
                string outcome = "ok";
                try
                {
                    value = method(x);
                    int expected = name switch
                    {
                        "Shared" => unchecked(22 * x + 160),
                        "Original" => x,
                        "Copy" => unchecked(4 * x + 51),
                        "Independent" => unchecked(4 * x + 10),
                        "ClassDefault" => unchecked(x - 10),
                        "RoundTrip" => unchecked(6 * (x + 10)),
                        "MatchStruct" => 5,
                        "MatchClass" => 3,
                        "MatchOther" => 0,
                        _ => value
                    };
                    if (value != expected)
                        throw new InvalidDataException($"{name}({x}) unexpectedly returned {value}");
                }
                catch (InvalidCastException) when ((x < 0 && name is "CastInterface" or "CastClass")
                    || (name == "Unbox" && x == -1))
                {
                    outcome = "invalid";
                    ++invalid;
                }
                catch (NullReferenceException) when (name == "Unbox" && x == 0)
                {
                    outcome = "null";
                    ++nulls;
                }
                rows.WriteLine($"{x} {value} {outcome}");
            }
        }
        if (invalid != invalidCount || nulls != nullCount)
            throw new InvalidDataException("Unexpected cast or unbox failures");
        Console.WriteLine($"methods={methods.Length} rows={methods.Length * inputs.Length} invalid={invalid} nulls={nulls}");
    }

    public static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        CheckShape();
        Console.WriteLine(Environment.Version);
        Trace("dispatch.txt", [
            StructCases.Direct, StructCases.Shared, StructCases.Original, StructCases.Copy,
            StructCases.Independent, StructCases.ClassDefault, StructCases.RoundTrip
        ], 0, 0);
        Trace("casts.txt", [
            StructCases.MatchStruct, StructCases.MatchClass, StructCases.MatchOther,
            StructCases.CastInterface, StructCases.CastClass, StructCases.Unbox
        ], 5, 2);
    }
}
