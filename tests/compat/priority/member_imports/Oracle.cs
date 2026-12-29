using System;
using System.Globalization;
using System.Reflection;
using System.IO;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
Console.Error.WriteLine(Environment.Version);
foreach (var method in typeof(MemberImports).GetMethods(BindingFlags.Public | BindingFlags.Static |
                                                        BindingFlags.DeclaredOnly))
{
    var probe = method.CreateDelegate<Func<int, int>>();
    Console.Write($"MemberImports\t{method.Name}");
    foreach (int value in new int[] { 0, 1, -1, int.MinValue, int.MaxValue })
        Console.Write($"\t{probe(value)}");
    Console.WriteLine();
}

// The native host alone reads these separate single-byte variants.
var input = File.ReadAllBytes(Path.Combine(AppContext.BaseDirectory, "Left.dll"));
using var pe = new PEReader(new MemoryStream(input));
var metadata = pe.GetMetadataReader();
int start = pe.PEHeaders.MetadataStartOffset;
void Change(string file, int offset, byte expected, byte replacement)
{
    if (input[offset] != expected) throw new InvalidDataException(file);
    byte[] image = (byte[])input.Clone();
    image[offset] = replacement;
    File.WriteAllBytes(file + ".dll", image);
}

Change("WrongVersion", start + metadata.GetTableMetadataOffset(TableIndex.Assembly) + 4, 1, 7);
foreach (var handle in metadata.TypeDefinitions)
{
    var type = metadata.GetTypeDefinition(handle);
    if (!metadata.StringComparer.Equals(type.Name, "Origin`1")) continue;
    foreach (var parameter in type.GetGenericParameters())
    {
        int row = MetadataTokens.GetRowNumber(parameter) - 1;
        int location = start + metadata.GetTableMetadataOffset(TableIndex.GenericParam)
                       + row * metadata.GetTableRowSize(TableIndex.GenericParam);
        Change("Constrained", location + 2, 0, (byte)GenericParameterAttributes.NotNullableValueTypeConstraint);
    }
    foreach (var item in type.GetFields())
    {
        var field = metadata.GetFieldDefinition(item);
        if (!metadata.StringComparer.Equals(field.Name, "Item")) continue;
        var blob = metadata.GetBlobBytes(field.Signature);
        if (!blob.AsSpan().SequenceEqual(new byte[] { 6, 0x13, 0 })) throw new InvalidDataException();
        int offset = start + metadata.GetHeapMetadataOffset(HeapIndex.Blob)
                     + MetadataTokens.GetHeapOffset(field.Signature);
        Change("WrongSlot", offset + 3, 0, 1);
    }
}
