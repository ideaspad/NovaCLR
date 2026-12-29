using System.Buffers.Binary;
using System.Globalization;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.Loader;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
byte[] original = File.ReadAllBytes(typeof(RefSlots).Assembly.Location);
using var reader = new PEReader(new MemoryStream(original));
var metadata = reader.GetMetadataReader();

MethodDefinitionHandle Find(string owner, string name)
{
    var type = metadata.TypeDefinitions.Single(handle =>
        metadata.StringComparer.Equals(metadata.GetTypeDefinition(handle).Name, owner));
    return metadata.GetTypeDefinition(type).GetMethods().Single(handle =>
        metadata.StringComparer.Equals(metadata.GetMethodDefinition(handle).Name, name));
}

// Use the same ldnull, ldftn, newobj sequence as delegate_refs/open. Only the
// method operand changes, so every Invoke keeps the original delegate signature.
int Operand(string entry, string name)
{
    int rva = metadata.GetMethodDefinition(Find("RefSlots", entry)).RelativeVirtualAddress;
    var body = reader.GetMethodBody(rva);
    if (!reader.PEHeaders.TryGetDirectoryOffset(new DirectoryEntry(rva, body.Size), out int offset))
        throw new InvalidDataException(entry);
    var il = body.GetILBytes()!;
    int start = original.AsSpan(offset, body.Size).IndexOf(il);
    byte[] pattern = [0x14, 0xfe, 0x06, 0, 0, 0, 0, 0x73];
    BinaryPrimitives.WriteInt32LittleEndian(pattern.AsSpan(3), MetadataTokens.GetToken(Find("RefSlots", name)));
    int index = il.AsSpan().IndexOf(pattern);
    if (start <= 0 || index < 0 || il.AsSpan().LastIndexOf(pattern) != index)
        throw new InvalidDataException($"Expected one {name} in {entry}");
    File.AppendAllText("sites.tsv", $"{entry}\t{name}\tIL_{index + 1:X4}\tIL_{index + 7:X4}\n");
    return offset + start + index + 3;
}

void Direction(byte[] image, ushort flags)
{
    var invoke = metadata.GetMethodDefinition(Find("Change", "Invoke"));
    var receiver = invoke.GetParameters().Single(h => metadata.GetParameter(h).SequenceNumber == 1);
    int start = reader.PEHeaders.MetadataStartOffset + metadata.GetTableMetadataOffset(TableIndex.Param);
    int offset = start + (MetadataTokens.GetRowNumber(receiver) - 1) * metadata.GetTableRowSize(TableIndex.Param);
    if (BinaryPrimitives.ReadUInt16LittleEndian(image.AsSpan(offset)) != 0)
        throw new InvalidDataException("Expected an unqualified ref parameter");
    BinaryPrimitives.WriteUInt16LittleEndian(image.AsSpan(offset), flags);
}

void ReadOnlyElement(byte[] image)
{
    int rva = metadata.GetMethodDefinition(Find("RefSlots", "ArrayElement")).RelativeVirtualAddress;
    var body = reader.GetMethodBody(rva);
    if (!reader.PEHeaders.TryGetDirectoryOffset(new DirectoryEntry(rva, body.Size), out int offset))
        throw new InvalidDataException("ArrayElement");
    var il = body.GetILBytes()!;
    int start = original.AsSpan(offset, body.Size).IndexOf(il);
    // The first ldc.i4 256, ldelema is the array argument of Invoke. Reuse
    // the same five bytes for ldc.i4.0, nop, nop, readonly. before ldelema.
    byte[] pattern = [0x20, 0, 1, 0, 0, 0x8f];
    int index = il.AsSpan().IndexOf(pattern);
    if (start <= 0 || index < 0 || il[index + 10] != 0x02 || il[index + 11] != 0x6f)
        throw new InvalidDataException("Expected array element followed by ldarg.0, callvirt");
    byte[] replacement = [0x16, 0, 0, 0xfe, 0x1e];
    replacement.CopyTo(image, offset + start + index);
    File.WriteAllText("readonly.txt", $"IL_{index + 11:X4}");
}

string[] entries = ["Single", "Multicast", "Reuse", "StopAndRecover", "ByValue",
                    "ByRefRelay", "ArrayElement", "Healthy"];
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
var direct = new[] { "Single", "Multicast", "StopAndRecover", "ArrayElement" }
    .Select(e => Operand(e, "Forward")).ToArray();
int fail = Operand("StopAndRecover", "ForwardFailure");
int copy = Operand("ByValue", "ForwardCopy");
int tick = Operand("ByRefRelay", "ForwardTick");
foreach (string mode in new[] { "Forward", "Instance", "WrongOwner", "WrongArgument", "WrongResult",
                               "Copy", "InReceiver", "OutReceiver", "ReadOnlyElement" })
{
    byte[] image = (byte[])original.Clone();
    void Patch(int site, string owner, string name) =>
        BinaryPrimitives.WriteInt32LittleEndian(image.AsSpan(site), MetadataTokens.GetToken(Find(owner, name)));

    switch (mode)
    {
        case "Instance":
            foreach (int site in direct) Patch(site, "Counter", "Step");
            Patch(fail, "Counter", "Fail");
            Patch(tick, "Counter", "Advance");
            break;
        case "InReceiver":
        case "OutReceiver":
            Patch(direct[0], "Counter", "Step");
            Direction(image, mode == "InReceiver" ? (ushort)1 : (ushort)2);
            break;
        case "WrongOwner": Patch(direct[0], "Twin", "Step"); break;
        case "WrongArgument": Patch(direct[0], "Counter", "OtherArgument"); break;
        case "WrongResult": Patch(direct[0], "Counter", "OtherResult"); break;
        case "Copy": Patch(copy, "Counter", "Step"); break;
        case "ReadOnlyElement":
            Patch(direct[^1], "Counter", "Step");
            ReadOnlyElement(image);
            break;
    }
    File.WriteAllBytes(mode + ".dll", image);
    if (mode is not ("Forward" or "Instance")) continue;
    var context = new AssemblyLoadContext(mode, isCollectible: true);
    var assembly = context.LoadFromStream(new MemoryStream(image));
    var type = assembly.GetType("RefSlots", true)!;
    using var output = new StreamWriter(mode + ".tsv");
    foreach (string entry in entries)
    {
        var invoke = type.GetMethod(entry)!.CreateDelegate<Func<int, int>>();
        output.WriteLine($"RefSlots\t{entry}\t" + string.Join("\t", inputs.Select(invoke)));
    }
    context.Unload();
}
Console.WriteLine(Environment.Version);
