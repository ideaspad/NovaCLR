using System;
using System.Buffers.Binary;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.Loader;
using System.Security.Cryptography;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
var original = File.ReadAllBytes(typeof(SlotCases).Assembly.Location);
using var pe = new PEReader(new MemoryStream(original));
var md = pe.GetMetadataReader();
var start = pe.PEHeaders.MetadataStartOffset;
int Row(string name) => MetadataTokens.GetRowNumber(md.TypeReferences.Single(h =>
    md.StringComparer.Equals(md.GetTypeReference(h).Namespace, "System") &&
    md.StringComparer.Equals(md.GetTypeReference(h).Name, name)));
int source = Row("Delegate"), multi = Row("MulticastDelegate"), obj = Row("Object");
if (source > 31 || multi > 31 || md.GetTableRowSize(TableIndex.MemberRef) != 6)
    throw new InvalidDataException("Expected a small fixture with one-byte TypeDefOrRef signatures");

var members = new Dictionary<string, MemberReferenceHandle>();
string[] names = ["Equals", "GetHashCode", "op_Equality", "op_Inequality", "GetInvocationList"];
foreach (var handle in md.MemberReferences)
{
    var entry = md.GetMemberReference(handle);
    string name = md.GetString(entry.Name);
    if (!names.Contains(name)) continue;
    int expected = name is "Equals" or "GetHashCode" ? obj : source;
    if (entry.Parent.Kind != HandleKind.TypeReference ||
        MetadataTokens.GetRowNumber(entry.Parent) != expected)
        throw new InvalidDataException("Unexpected compiler owner for " + name);
    members.Add(name, handle);
}

void Retarget(byte[] image, string name, int target, bool parameters)
{
    var handle = members[name];
    int offset = start + md.GetTableMetadataOffset(TableIndex.MemberRef)
               + (MetadataTokens.GetRowNumber(handle) - 1) * md.GetTableRowSize(TableIndex.MemberRef);
    BinaryPrimitives.WriteUInt16LittleEndian(image.AsSpan(offset), checked((ushort)((target << 3) | 1)));
    if (!parameters) return;

    // The two operator entries may share a single #Blob signature.
    var signature = md.GetMemberReference(handle).Signature;
    int blob = start + md.GetHeapMetadataOffset(HeapIndex.Blob) + MetadataTokens.GetHeapOffset(signature);
    byte from = checked((byte)((source << 2) | 1));
    byte[] expected = [7, 0, 2, 2, 0x12, from, 0x12, from];
    if (!original.AsSpan(blob, expected.Length).SequenceEqual(expected))
        throw new InvalidDataException("Unexpected operator signature");
    image[blob + 5] = image[blob + 7] = checked((byte)((multi << 2) | 1));
}

void WriteDirectCall()
{
    var method = md.MethodDefinitions.Select(md.GetMethodDefinition)
        .Single(m => md.StringComparer.Equals(m.Name, "Exercise"));
    int rva = method.RelativeVirtualAddress;
    var body = pe.GetMethodBody(rva);
    if (!pe.PEHeaders.TryGetDirectoryOffset(new DirectoryEntry(rva, body.Size), out var offset))
        throw new InvalidDataException("Invalid exercise body");
    var il = body.GetILBytes();
    int header = original.AsSpan(offset, body.Size).IndexOf(il);
    Span<byte> call = stackalloc byte[5];
    call[0] = 0x6f; // callvirt
    BinaryPrimitives.WriteInt32LittleEndian(call[1..], MetadataTokens.GetToken(members["GetHashCode"]));
    int site = il.AsSpan().IndexOf(call);
    if (header <= 0 || site < 0)
        throw new InvalidDataException("Expected a virtual GetHashCode call");
    byte[] image = (byte[])original.Clone();
    image[offset + header + site] = 0x28; // call
    File.WriteAllBytes("direct.dll", image);
}

WriteDirectCall();
foreach (string mode in new[] { "ordinary", "base", "multi", "wrong" })
{
    byte[] image = (byte[])original.Clone();
    if (mode == "wrong")
    {
        // Keep Delegate parameters on a MulticastDelegate operator reference.
        Retarget(image, "op_Equality", multi, false);
        File.WriteAllBytes(mode + ".dll", image);
        continue;
    }
    foreach (string name in names)
    {
        if (mode == "multi") Retarget(image, name, multi, name.StartsWith("op_", StringComparison.Ordinal));
        if (mode == "base" && name is ("Equals" or "GetHashCode")) Retarget(image, name, source, false);
    }

    File.WriteAllBytes(mode + ".dll", image);
    var context = new AssemblyLoadContext(mode, isCollectible: true);
    var assembly = context.LoadFromStream(new MemoryStream(image));
    var entry = assembly.GetType("SlotCases", throwOnError: true).GetMethod("Exercise");
    var call = entry.CreateDelegate<Func<int, int>>();
    int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
    string line = "SlotCases\tExercise\t" + string.Join("\t", inputs.Select(call));
    File.WriteAllText(mode + ".tsv", line + "\n");
    context.Unload();
    Console.WriteLine($"{mode} {Convert.ToHexString(SHA256.HashData(image))}");
}
File.WriteAllLines("tokens.tsv", names.Select(name =>
    $"{name}\t{MetadataTokens.GetToken(members[name]):X8}"));
Console.WriteLine($"dotnet {Environment.Version}");
