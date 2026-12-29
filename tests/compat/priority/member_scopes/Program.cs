using System;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
Console.Error.WriteLine(Environment.Version);
foreach (var method in typeof(MemberScopes).GetMethods(BindingFlags.Public | BindingFlags.Static |
                                                       BindingFlags.DeclaredOnly))
{
    var probe = method.CreateDelegate<Func<int, int>>();
    Console.Write($"MemberScopes\t{method.Name}");
    foreach (int input in new int[] { 0, 1, -1, int.MinValue, int.MaxValue })
        Console.Write($"\t{probe(input)}");
    Console.WriteLine();
}

// Only the original assembly is passed to .NET. The two malformed versions
// are standalone copies for the native hosts' rejection and recovery checks.
byte[] image = File.ReadAllBytes(typeof(MemberScopes).Assembly.Location);
using var reader = new PEReader(new MemoryStream(image));
var metadata = reader.GetMetadataReader();

TypeDefinitionHandle Find(string name)
{
    foreach (var handle in metadata.TypeDefinitions)
        if (metadata.StringComparer.Equals(metadata.GetTypeDefinition(handle).Name, name))
            return handle;
    throw new InvalidDataException(name);
}

void Change(string mode, BlobHandle blob, byte[] expected, int index, byte replacement)
{
    int start = reader.PEHeaders.MetadataStartOffset + metadata.GetHeapMetadataOffset(HeapIndex.Blob);
    int offset = start + MetadataTokens.GetHeapOffset(blob);
    if (image[offset] != expected.Length || !expected.AsSpan().SequenceEqual(metadata.GetBlobBytes(blob)))
        throw new InvalidDataException(mode);
    var copy = (byte[])image.Clone();
    copy[offset + 1 + index] = replacement;
    File.WriteAllBytes(mode + ".dll", copy);
}

var box = metadata.GetTypeDefinition(Find("Box`1"));
foreach (var field in box.GetFields())
{
    var def = metadata.GetFieldDefinition(field);
    if (metadata.StringComparer.Equals(def.Name, "Item"))
        Change("WrongSlot", def.Signature, [0x06, 0x13, 0x00], 2, 1);
}

var route = Find("Route`1");
var parent = (TypeSpecificationHandle)metadata.GetTypeDefinition(route).BaseType;
byte Coded(TypeDefinitionHandle handle) => checked((byte)(MetadataTokens.GetRowNumber(handle) << 2));
Change("Cycle", metadata.GetTypeSpecification(parent).Signature,
       [0x15, 0x12, Coded(Find("Origin`1")), 1, 0x13, 0], 2, Coded(route));
