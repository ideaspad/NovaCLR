using System;
using System.Buffers.Binary;
using System.Globalization;
using System.IO;
using System.Reflection;

internal static class Program
{
    private static void VerifyType(string name, int offset, byte opcode, Type expected)
    {
        var method = typeof(BoxCases).GetMethod(name);
        var il = method.GetMethodBody().GetILAsByteArray();
        if (il.Length < offset + 5 || il[offset] != opcode ||
            method.Module.ResolveType(BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(offset + 1))) != expected)
            throw new InvalidDataException($"{name} IL changed: {Convert.ToHexString(il)}");
    }

    private static void VerifyStringBox(string name, string operation, int call, int box, Type type)
    {
        var method = typeof(BoxCases).GetMethod(name);
        var il = method.GetMethodBody().GetILAsByteArray();
        var target = method.Module.ResolveMethod(BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(call + 1)));
        if (il[call] != 0x28 || target.DeclaringType != typeof(string) || target.Name != operation)
            throw new InvalidDataException($"{name}: expected string.{operation}");
        VerifyType(name, box, 0x8c, type);
    }

    public static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        VerifyType("ReadDateTime", 1, 0xa5, typeof(DateTime));
        VerifyType("IsDateTime", 1, 0x75, typeof(DateTime));
        VerifyType("IsDateTimeOffset", 1, 0x75, typeof(DateTimeOffset));
        VerifyType("IsDateOnly", 1, 0x75, typeof(DateOnly));
        VerifyType("IsTimeOnly", 1, 0x75, typeof(TimeOnly));
        VerifyType("AsNullable", 1, 0x75, typeof(int?));
        VerifyType("AsNullable", 6, 0xa5, typeof(int?));
        VerifyType("ReadOptionalUInt", 1, 0xa5, typeof(uint?));
        VerifyType("BoxOptionalUInt", 1, 0x8c, typeof(uint?));
        VerifyType("CheckUInt", 1, 0x75, typeof(uint?));
        VerifyType("CheckUInt", 6, 0xa5, typeof(uint?));
        VerifyType("ReadOptionalLong", 1, 0xa5, typeof(long?));
        VerifyType("ReadOptionalULong", 1, 0xa5, typeof(ulong?));
        VerifyType("BoxOptionalULong", 1, 0x8c, typeof(ulong?));
        VerifyType("CheckULong", 1, 0x75, typeof(ulong?));
        VerifyType("CheckULong", 6, 0xa5, typeof(ulong?));
        VerifyType("ReadOptionalFloat", 1, 0x75, typeof(float?));
        VerifyType("ReadOptionalFloat", 6, 0xa5, typeof(float?));
        VerifyType("ReadOptionalDouble", 1, 0x75, typeof(double?));
        VerifyType("ReadOptionalDouble", 6, 0xa5, typeof(double?));
        VerifyType("RoundTrip", 1, 0x8c, typeof(int));
        VerifyType("Alias", 1, 0x8c, typeof(int));
        VerifyType("Distinct", 1, 0x8c, typeof(int));
        VerifyType("Distinct", 7, 0x8c, typeof(int));
        VerifyType("Read", 1, 0xa5, typeof(int));
        VerifyType("IsInt", 1, 0x75, typeof(int));
        VerifyType("ReadChar", 1, 0xa5, typeof(char));
        VerifyType("ReadBool", 1, 0xa5, typeof(bool));
        VerifyType("IsChar", 1, 0x75, typeof(char));
        VerifyType("IsBool", 1, 0x75, typeof(bool));
        VerifyType("BoxUInt", 1, 0x8c, typeof(uint));
        foreach (var (suffix, type) in new[] {
            ("SByte", typeof(sbyte)), ("Byte", typeof(byte)), ("Int16", typeof(short)),
            ("UInt16", typeof(ushort)), ("UInt", typeof(uint)) })
        {
            int boxOffset = type == typeof(uint) ? 1 : 2;
            VerifyType("RoundTrip" + suffix, boxOffset, 0x8c, type);
            VerifyType("Identify" + suffix, boxOffset, 0x8c, type);
            VerifyType("Read" + suffix, 1, 0xa5, type);
            VerifyType("Is" + suffix, 1, 0x75, type);
        }
        VerifyType("AsMarker", 1, 0x74, typeof(Marker));
        VerifyStringBox("BoxChar", "get_Chars", 8, 13, typeof(char));
        VerifyStringBox("CharAsInt", "get_Chars", 8, 13, typeof(int));
        VerifyStringBox("BoxBool", "op_Equality", 21, 26, typeof(bool));
        VerifyStringBox("BoolAsInt", "op_Equality", 21, 29, typeof(int));
        using var rows = new StreamWriter("rows.txt");
        Func<int, int>[] calls =
        {
            BoxCases.RoundTrip, BoxCases.Alias, BoxCases.Distinct, BoxCases.Copy,
            BoxCases.TestInt, BoxCases.Unbox, BoxCases.Cast,
            BoxCases.BoxChar, BoxCases.CharAsInt, BoxCases.BoxBool, BoxCases.BoolAsInt,
            BoxCases.IdentifyInt, BoxCases.IdentifyChar, BoxCases.IdentifyBool,
            BoxCases.CrossInt, BoxCases.CrossChar, BoxCases.CrossBool,
            BoxCases.NullChar, BoxCases.NullBool, BoxCases.BoxUInt,
            BoxCases.RoundTripSByte, BoxCases.RoundTripByte, BoxCases.RoundTripInt16,
            BoxCases.RoundTripUInt16, BoxCases.RoundTripUInt,
            BoxCases.IdentifySByte, BoxCases.IdentifyByte, BoxCases.IdentifyInt16,
            BoxCases.IdentifyUInt16, BoxCases.IdentifyUInt,
            BoxCases.IdentifyDateTime, BoxCases.IdentifyDateTimeOffset,
            BoxCases.IdentifyDateOnly, BoxCases.IdentifyTimeOnly, BoxCases.IdentifyOther,
            BoxCases.NullableMatch, BoxCases.NullableMiss, BoxCases.NullableEnum, BoxCases.UnboxDateTime,
            BoxCases.OptionalLong, BoxCases.OptionalLongCast, BoxCases.OptionalFloat,
            BoxCases.OptionalDouble, BoxCases.OptionalMismatch,
            BoxCases.OptionalULong, BoxCases.OptionalULongCast, BoxCases.OptionalULongIdentity,
            BoxCases.OptionalUInt, BoxCases.OptionalUIntCast, BoxCases.OptionalUIntIdentity,
            BoxCases.OptionalUnsignedEquality
        };
        int[] inputs = {
            int.MinValue, -8, -1, 0, 1, 7, int.MaxValue, 0, -1, 11, -2,
            -32769, -32768, -129, -128, 127, 128, 255, 256, 32767, 32768, 65535, 65536
        };
        int invalid = 0, nulls = 0;
        foreach (var call in calls)
        {
            foreach (int x in inputs)
            {
                int value = 0;
                string error = "ok";
                try
                {
                    value = call(x);
                    int expected = call.Method.Name switch
                    {
                        "IdentifyBool" => 1, "IdentifyChar" => 2, "IdentifyInt" => 4,
                        "IdentifyUInt" => 8, "IdentifySByte" => 16, "IdentifyByte" => 32,
                        "IdentifyInt16" => 64, "IdentifyUInt16" => 128,
                        "IdentifyDateTime" => 1, "IdentifyDateTimeOffset" => 2,
                        "IdentifyDateOnly" => 4, "IdentifyTimeOnly" => 8,
                        "NullableMatch" => x, "NullableMiss" or "NullableEnum" => -31,
                        "IdentifyOther" or "BoxUInt" => 0,
                        "OptionalULongIdentity" or "OptionalUIntIdentity" => 5 + 16 * 10,
                        "OptionalUInt" => x,
                        "OptionalUnsignedEquality" => 3 + 4 * 2 + 16 * 3,
                        "OptionalULong" => x == 0 ? 73 : x ^ 9,
                        _ => value
                    };
                    if (value != expected)
                        throw new InvalidDataException("Boxed type identity mismatch");
                }
                catch (NullReferenceException) when (x == 0 &&
                    call.Method.Name is "Unbox" or "NullChar" or "NullBool" or "UnboxDateTime")
                {
                    error = "null";
                    ++nulls;
                }
                catch (InvalidCastException) when ((call.Method.Name == "Cast" && x > 0) ||
                                                  (x < 0 && call.Method.Name is "Unbox" or "UnboxDateTime"
                                                      or "OptionalLongCast" or "OptionalULongCast" or "OptionalUIntCast") ||
                    (x <= 0 && call.Method.Name is "CrossInt" or "CrossChar" or "CrossBool"))
                {
                    error = "invalid";
                    ++invalid;
                }
                rows.WriteLine($"{call.Method.Name} {x} {value} {error}");
            }
        }
        if (invalid != 90 || nulls != 8)
            throw new InvalidDataException("Unexpected boxing failures");
        Console.WriteLine(Environment.Version);
        Console.WriteLine($"methods={calls.Length} rows={calls.Length * inputs.Length} invalid={invalid} nulls={nulls}");
    }
}
