using System;
using System.Buffers.Binary;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Runtime.CompilerServices;
using static SizeCases;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
var entries = new HashSet<string>();
using var cases = new StreamWriter("sizes.txt");

void Check<T>(Func<int> call, int expected) where T : unmanaged
{
    var method = call.Method;
    var il = method.GetMethodBody().GetILAsByteArray();
    if (!entries.Add(method.Name) || method.DeclaringType != typeof(SizeCases) ||
        !method.IsStatic || method.GetParameters().Length != 0 ||
        il.Length != 7 || il[0] != 0xfe || il[1] != 0x1c || il[6] != 0x2a)
    {
        throw new InvalidDataException($"Unexpected sizeof IL for {method}");
    }
    int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(2));
    bool local = typeof(T).Module == method.Module;
    if (method.Module.ResolveType(token) != typeof(T) ||
        (token >> 24) != (local ? 0x02 : 0x1b) ||
        RuntimeHelpers.IsReferenceOrContainsReferences<T>())
    {
        throw new InvalidDataException($"Unexpected sizeof operand {token:X8} for {method}");
    }
    int value = call();
    if (value != expected || Unsafe.SizeOf<T>() != expected)
    {
        throw new InvalidDataException($"{method.Name} expected {expected}, returned {value}");
    }
    string kind = local ? "TypeDef" : "TypeSpec";
    cases.WriteLine($"{method.Name} {kind} {value} 0x{method.MetadataToken:X8} 0x{token:X8}");
}

Check<Empty>(EmptySize, 1);
Check<Natural>(NaturalSize, 12);
Check<PackedOne>(PackedOneSize, 7);
Check<PackedTwo>(PackedTwoSize, 8);
Check<Explicit>(ExplicitSize, 13);
Check<Nested>(NestedSize, 24);
Check<WithEmpty>(WithEmptySize, 3);
Check<Pair>(PairSize, 8);
Check<Triple>(TripleSize, 12);
Check<Quad>(QuadSize, 16);
Check<(byte, byte)>(ByteTupleSize, 2);
Check<(int, int)>(PairTupleSize, 8);
// ValueTuple<T1,T2,T3> uses auto layout. The .NET 10 x64 reference pads
// this form to 16 bytes, while the local sequential Triple occupies 12.
Check<(int, int, int)>(TripleTupleSize, 16);
Check<(long, long)>(LongTupleSize, 16);
if (entries.Count != typeof(SizeCases).GetMethods(
        BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly).Length)
{
    throw new InvalidDataException("Missing sizeof entry");
}
Console.WriteLine($"{Environment.Version} {entries.Count}");
