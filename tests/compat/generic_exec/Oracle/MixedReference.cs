using System.Buffers.Binary;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using static MixedCases;

internal static class MixedReference
{
    private static readonly Module Module = typeof(MixedCases).Module;

    private static MethodInfo Definition(string name) =>
        typeof(MixedCases).GetMethod(name, BindingFlags.NonPublic | BindingFlags.Static)!;

    private static int Token(byte[] bytes, int offset) =>
        BinaryPrimitives.ReadInt32LittleEndian(bytes.AsSpan(offset));

    private static void VerifyCalls(string wrapper, string name, params Type[] types)
    {
        byte[] il = typeof(MixedCases).GetMethod(wrapper)!.GetMethodBody()!.GetILAsByteArray()!;
        var calls = new List<Type>();
        for (int i = 0; i < il.Length;)
        {
            switch (il[i++])
            {
                case 0x02 or 0x06 or 0x07 or >= 0x15 and <= 0x1e or 0x2a or 0x58 or 0x59 or 0x5a:
                case 0x5f or 0x69 or 0x8e:
                    break;
                case 0x12 or 0x1f or >= 0x2b and <= 0x37:
                    ++i;
                    break;
                case 0x6f or 0x72 or 0x7b or 0x7d or 0x8d:
                    i += 4;
                    break;
                case 0x28:
                    int token = Token(il, i);
                    if ((token >> 24) != 0x2b || Module.ResolveMethod(token) is not MethodInfo method ||
                        method.GetGenericMethodDefinition() != Definition(name))
                        throw new InvalidDataException($"Unexpected call in {wrapper}");
                    calls.Add(method.GetGenericArguments().Single());
                    i += 4;
                    break;
                default:
                    throw new InvalidDataException($"Unexpected {wrapper} IL {Convert.ToHexString(il)}");
            }
        }
        if (!calls.SequenceEqual(types))
            throw new InvalidDataException($"Unexpected call order in {wrapper}");
    }

    private static void VerifyMeasure()
    {
        var measure = Definition("Measure");
        var parameter = measure.GetGenericArguments().Single();
        var constraints = parameter.GetGenericParameterConstraints();
        var contract = typeof(IMeasure).GetMethod("Read")!;
        byte[] il = measure.GetMethodBody()!.GetILAsByteArray()!;
        if (!parameter.GenericParameterAttributes.HasFlag(GenericParameterAttributes.NotNullableValueTypeConstraint)
            || !constraints.Contains(typeof(IMeasure)) || !constraints.Contains(typeof(ValueType))
            || il.Length != 14 || !il.AsSpan(0, 4).SequenceEqual(new byte[] { 0x0f, 0, 0xfe, 0x16 })
            || (Token(il, 4) >> 24) != 0x1b || il[8] != 0x6f || il[13] != 0x2a
            || Module.ResolveMethod(Token(il, 9)) != contract)
            throw new InvalidDataException($"Unexpected constrained call {Convert.ToHexString(il)}");
        foreach (var type in new[] { typeof(ImplicitSize), typeof(ExplicitSize) })
        {
            var map = type.GetInterfaceMap(typeof(IMeasure));
            var method = map.TargetMethods.Single();
            bool implicitSlot = type == typeof(ImplicitSize);
            if (Module.ResolveType(Token(il, 4), null, [type]) != type ||
                map.InterfaceMethods.Single() != contract || method.DeclaringType != type ||
                method.IsPublic != implicitSlot || (method == type.GetMethod("Read")) != implicitSlot)
                throw new InvalidDataException($"Unexpected interface mapping for {type}");
            Console.WriteLine($"Measure<{type.Name}> {Convert.ToHexString(il)} {method.Name} 0x{method.MetadataToken:X8}");
        }
        VerifyCalls(nameof(Implicit), "Measure", typeof(ImplicitSize));
        VerifyCalls(nameof(Explicit), "Measure", typeof(ExplicitSize));
        VerifyCalls(nameof(Ordered), "Measure", typeof(ImplicitSize), typeof(ExplicitSize));
        VerifyCalls(nameof(Reversed), "Measure", typeof(ExplicitSize), typeof(ImplicitSize));
    }

    // Change only the closed argument, leaving the i32(i32) evaluation stack valid.
    private static void CheckBound()
    {
        VerifyCalls(nameof(Strings), "RequireStrings", typeof(string[]));
        VerifyCalls(nameof(Elements), "Project", typeof(byte), typeof(char), typeof(string), typeof(object));
        try
        {
            Definition("RequireStrings").MakeGenericMethod(typeof(object[]));
            throw new InvalidDataException("Expected an unsatisfied IList<string> constraint");
        }
        catch (ArgumentException) { }
        byte[] bytes = File.ReadAllBytes(Module.FullyQualifiedName);
        using var pe = new PEReader(new MemoryStream(bytes));
        var metadata = pe.GetMetadataReader();
        var il = typeof(MixedCases).GetMethod(nameof(Strings))!.GetMethodBody()!.GetILAsByteArray()!;
        var spec = (MethodSpecificationHandle)MetadataTokens.EntityHandle(Token(il, il.Length - 5));
        var signature = metadata.GetMethodSpecification(spec).Signature;
        int position = pe.PEHeaders.MetadataStartOffset + metadata.GetHeapMetadataOffset(HeapIndex.Blob)
            + MetadataTokens.GetHeapOffset(signature);
        if (!bytes.AsSpan(position, 5).SequenceEqual(new byte[] { 4, 0x0a, 1, 0x1d, 0x0e }))
            throw new InvalidDataException("Unexpected string array MethodSpec");
        bytes[position + 4] = 0x1c;
        File.WriteAllBytes("bad-bound.dll", bytes);

        // An equal storage width must not substitute char[] for short[] at a call site.
        bytes[position + 4] = 0x0e;
        VerifyCalls(nameof(Length16), "Project", typeof(short));
        il = typeof(MixedCases).GetMethod(nameof(Length16))!.GetMethodBody()!.GetILAsByteArray()!;
        if (!il.AsSpan(il.Length - 3).SequenceEqual(new byte[] { 0x8e, 0x69, 0x2a }))
            throw new InvalidDataException("Expected ldlen, conv.i4 and ret");
        spec = (MethodSpecificationHandle)MetadataTokens.EntityHandle(Token(il, il.Length - 7));
        signature = metadata.GetMethodSpecification(spec).Signature;
        position = pe.PEHeaders.MetadataStartOffset + metadata.GetHeapMetadataOffset(HeapIndex.Blob)
            + MetadataTokens.GetHeapOffset(signature);
        if (!bytes.AsSpan(position, 4).SequenceEqual(new byte[] { 3, 0x0a, 1, 0x06 }))
            throw new InvalidDataException("Unexpected short MethodSpec");
        bytes[position + 3] = 0x03;
        File.WriteAllBytes("bad-element.dll", bytes);
    }

    internal static void Verify()
    {
        CheckBound();
        VerifyMeasure();
        VerifyCalls(nameof(Combined), "Identity", typeof(int), typeof(string), typeof(Tiny));
        VerifyCalls(nameof(Nested), "Forward", typeof(Tiny), typeof(string), typeof(int));
        byte[] relay = Definition("Forward").GetMethodBody()!.GetILAsByteArray()!;
        byte[] empty = Definition("Empty").GetMethodBody()!.GetILAsByteArray()!;
        if (relay.Length != 7 || relay[0] != 2 || relay[1] != 0x28 || relay[6] != 0x2a ||
            (Token(relay, 2) >> 24) != 0x2b || empty.Length != 10 ||
            !empty.AsSpan(0, 4).SequenceEqual(new byte[] { 0x12, 0, 0xfe, 0x15 }) ||
            (Token(empty, 4) >> 24) != 0x1b || empty[8] != 6 || empty[9] != 0x2a)
            throw new InvalidDataException($"Unexpected forwarding or default IL {Convert.ToHexString(empty)}");
        foreach (Type type in new[] { typeof(int), typeof(string), typeof(Tiny) })
        {
            if (Module.ResolveMethod(Token(relay, 2), null, [type]) is not MethodInfo callee ||
                callee.GetGenericMethodDefinition() != Definition("Identity") ||
                callee.GetGenericArguments().Single() != type ||
                Module.ResolveType(Token(empty, 4), null, [type]) != type)
                throw new InvalidDataException($"Unexpected method substitution for {type}");
        }
        Console.WriteLine($"Forward {Convert.ToHexString(relay)} Empty {Convert.ToHexString(empty)}");
        using var trace = new StreamWriter("mixed.txt");
        int calls = 0;
        void Check(Func<int, int> method, Func<int, int> expected)
        {
            trace.Write(method.Method.Name);
            foreach (int x in new[] { int.MinValue, -7, -2, -1, 0, 1, 2, 3, int.MaxValue })
            {
                int value = method(x);
                if (value != expected(x))
                    throw new InvalidDataException($"{method.Method.Name}({x}) returned {value}");
                trace.Write($" {x} {value}");
                ++calls;
            }
            trace.WriteLine();
        }
        Check(Text, x => x < 0 ? 3 : 5);
        Check(Record, x => unchecked(x + 17));
        Check(Combined, x => unchecked(2 * x + 5));
        Check(Nested, x => unchecked((x < 0 ? -12 : -10) - x));
        Check(EmptyInt, x => x);
        Check(EmptyTiny, x => unchecked(-x));
        Check(Both, x => x);
        Check(Implicit, x => unchecked(x + 17));
        Check(Explicit, x => unchecked(3 * x - 4));
        Check(Ordered, x => unchecked(29 - x));
        Check(Reversed, x => unchecked(7 * x + 27));
        Check(Bytes, x => x & 255);
        Check(Chars, x => x & 65535);
        Check(References, x => x < 0 ? 14 : 15);
        Check(Strings, x => ~x);
        Check(Elements, x => x & 15);
        Check(Signed16, x => unchecked((short)(x ^ 0x8000)));
        Check(Unsigned16, x => x & 65535);
        Check(Length16, x => x & 3);
        Check(Null16, x => x < 0 ? -7 : 2);
        Check(Bounds16, x => x == 0 ? 0 : -5);
        if (calls != 189)
            throw new InvalidDataException("Missing mixed generic cases");
    }
}
