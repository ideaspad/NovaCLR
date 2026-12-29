using System;
using System.Buffers.Binary;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
Console.Error.WriteLine(Environment.Version);
Console.Error.WriteLine(Path.GetDirectoryName(typeof(object).Assembly.Location));
foreach (var method in typeof(PropertyInfo).GetMethods(BindingFlags.Instance | BindingFlags.Public |
                                                       BindingFlags.DeclaredOnly))
{
    if (method.Name is "GetValue" or "SetValue")
    {
        var body = method.GetMethodBody()?.GetILAsByteArray() ?? Array.Empty<byte>();
        Console.Error.WriteLine($"{method.MetadataToken:X8} {method} {(int)method.Attributes:X} " +
                                $"{Convert.ToHexString(method.Module.ResolveSignature(method.MetadataToken))} " +
                                $"{Convert.ToHexString(body)}");
    }
}
foreach (var method in typeof(MemberAccessors).GetMethods(BindingFlags.Public | BindingFlags.Static |
                                                          BindingFlags.DeclaredOnly))
{
    var probe = method.CreateDelegate<Func<int, int>>();
    Console.Write($"MemberAccessors\t{method.Name}");
    foreach (int value in new int[] { 0, 1, -1, int.MinValue, int.MaxValue })
        Console.Write($"\t{probe(value)}");
    Console.WriteLine();
}

foreach (var method in typeof(AccessorRejections).GetMethods(BindingFlags.Public | BindingFlags.Static |
                                                              BindingFlags.DeclaredOnly))
{
    var probe = method.CreateDelegate<Func<int, int>>();
    Console.Error.Write($"AccessorRejections\t{method.Name}");
    foreach (int value in new int[] { 0, 1, -1, int.MinValue, int.MaxValue })
    {
        try { Console.Error.Write($"\t{probe(value)}"); }
        catch (Exception ex) { Console.Error.Write($"\t{ex.GetType().FullName}"); }
    }
    Console.Error.WriteLine();
}

// The native host alone reads this mismatched property/accessor signature.
var bytes = File.ReadAllBytes(Path.Combine(AppContext.BaseDirectory, "Left.dll"));
using var pe = new PEReader(new MemoryStream(bytes));
var md = pe.GetMetadataReader();
var ordinary = default(BlobHandle);
foreach (var handle in md.PropertyDefinitions)
{
    var property = md.GetPropertyDefinition(handle);
    if (md.StringComparer.Equals(property.Name, "Plain")) ordinary = property.Signature;
}
if (ordinary.IsNil || !md.GetBlobBytes(ordinary).AsSpan().SequenceEqual(new byte[] { 0x28, 0, 8 }))
    throw new InvalidDataException();
foreach (var handle in md.PropertyDefinitions)
{
    var property = md.GetPropertyDefinition(handle);
    if (!md.StringComparer.Equals(property.Name, "Tile")) continue;
    var sig = md.GetBlobBytes(property.Signature);
    if (!sig.AsSpan().SequenceEqual(new byte[] { 0x28, 2, 8, 8, 8 })) throw new InvalidDataException();
    int offset = pe.PEHeaders.MetadataStartOffset + md.GetHeapMetadataOffset(HeapIndex.Blob)
                 + MetadataTokens.GetHeapOffset(property.Signature);
    if (bytes[offset] != sig.Length || bytes[offset + 5] != 8) throw new InvalidDataException();
    // Redirect just the Property signature to an existing zero-index
    // signature. The two accessor MethodDefs and IL remain unchanged.
    var wrongArity = (byte[])bytes.Clone();
    int rowSize = md.GetTableRowSize(TableIndex.Property);
    int column = pe.PEHeaders.MetadataStartOffset + md.GetTableMetadataOffset(TableIndex.Property)
                 + rowSize * (MetadataTokens.GetRowNumber(handle) - 1) + 4;
    if (rowSize != 6 || BinaryPrimitives.ReadUInt16LittleEndian(bytes.AsSpan(column)) !=
        MetadataTokens.GetHeapOffset(property.Signature)) throw new InvalidDataException();
    BinaryPrimitives.WriteUInt16LittleEndian(wrongArity.AsSpan(column),
        checked((ushort)MetadataTokens.GetHeapOffset(ordinary)));
    File.WriteAllBytes("WrongArity.dll", wrongArity);
    bytes[offset + 5] = 14;
    File.WriteAllBytes("WrongType.dll", bytes);
}
