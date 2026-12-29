using System.Buffers.Binary;
using System.Globalization;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.Loader;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
byte[] original = File.ReadAllBytes(typeof(OpenSlots).Assembly.Location);
using var reader = new PEReader(new MemoryStream(original));
var md = reader.GetMetadataReader();
MethodDefinitionHandle Find(string name) =>
    md.MethodDefinitions.Single(h => md.StringComparer.Equals(md.GetMethodDefinition(h).Name, name));
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
int exercise = PointerSite("Exercise", "Proxy", "ctor.txt");
foreach (string target in new[] { "Proxy", "Add", "Wrong" })
{
    byte[] image = (byte[])original.Clone();
    BinaryPrimitives.WriteInt32LittleEndian(image.AsSpan(exercise), MetadataTokens.GetToken(Find(target)));
    File.WriteAllBytes(target + ".dll", image);
    if (target == "Wrong") continue;
    var context = new AssemblyLoadContext(target, isCollectible: true);
    var assembly = context.LoadFromStream(new MemoryStream(image));
    var method = assembly.GetType("OpenSlots", true)!.GetMethod("Exercise")!;
    var invoke = method.CreateDelegate<Func<int, int>>();
    string line = "OpenSlots\tExercise\t" + string.Join("\t", inputs.Select(invoke));
    File.WriteAllText(target + ".tsv", line + "\n");
    context.Unload();
}

TypeDefinitionHandle FindType(string name) =>
    md.TypeDefinitions.Single(h => md.StringComparer.Equals(md.GetTypeDefinition(h).Name, name));

MethodDefinitionHandle FindOn(string owner, string name)
{
    var type = FindType(owner);
    return md.GetTypeDefinition(type).GetMethods().Single(h =>
        md.StringComparer.Equals(md.GetMethodDefinition(h).Name, name));
}

// Keep the delegate declarations fixed while changing only the ldftn operands.
int PointerSite(string name, string template, string output)
{
    int methodRva = md.GetMethodDefinition(Find(name)).RelativeVirtualAddress;
    var code = reader.GetMethodBody(methodRva);
    if (!reader.PEHeaders.TryGetDirectoryOffset(new DirectoryEntry(methodRva, code.Size), out int fileOffset))
        throw new InvalidDataException($"Missing method {name}");
    var instructions = code.GetILBytes()!;
    int start = original.AsSpan(fileOffset, code.Size).IndexOf(instructions);
    byte[] pattern = [0x14, 0xfe, 0x06, 0, 0, 0, 0, 0x73]; // ldnull, ldftn, newobj
    BinaryPrimitives.WriteInt32LittleEndian(pattern.AsSpan(3), MetadataTokens.GetToken(Find(template)));
    int operand = instructions.AsSpan().IndexOf(pattern);
    if (start <= 0 || operand < 0 || instructions.AsSpan().LastIndexOf(pattern) != operand)
        throw new InvalidDataException($"Unexpected method group encoding in {name}");
    File.WriteAllText(output, $"IL_{operand + 7:X4}");
    return fileOffset + start + operand + 3;
}

var sites = new[] { "Construct", "Custom" }.Select(name => PointerSite(name, "Template", $"{name}-ctor.txt")).ToArray();
foreach (var (variant, handle) in new[]
{
    ("Static", Find("Template")),
    ("Virtual", FindOn("Root", "Apply")),
    ("WrongInput", FindOn("Root", "Different")),
    ("WrongReturn", FindOn("Root", "WrongReturn")),
    ("WrongPrimitive", FindOn("Root", "WrongPrimitive")),
    ("WrongReceiver", FindOn("Branch", "Apply"))
})
{
    byte[] image = (byte[])original.Clone();
    foreach (int pointer in sites)
        BinaryPrimitives.WriteInt32LittleEndian(image.AsSpan(pointer), MetadataTokens.GetToken(handle));
    File.WriteAllBytes(variant + ".dll", image);
    if (variant.StartsWith("Wrong", StringComparison.Ordinal)) continue;
    var context = new AssemblyLoadContext(variant, isCollectible: true);
    var assembly = context.LoadFromStream(new MemoryStream(image));
    var owner = assembly.GetType("VirtualSlots", true)!;
    using var output = new StreamWriter(variant + ".tsv");
    foreach (string name in new[] { "Construct", "Custom", "CallSaved", "DirectBaseCall",
                                   "Rebind", "CloseShadow", "BindFromOverride", "NullBinding", "RebindDirectBase" })
    {
        var invoke = owner.GetMethod(name)!.CreateDelegate<Func<int, int>>();
        output.WriteLine($"VirtualSlots\t{name}\t" + string.Join("\t", inputs.Select(invoke)));
    }
    context.Unload();
}
int defaultSite = PointerSite("RawDefault", "ViaDefault", "RawDefault-ctor.txt");
int genericSite = PointerSite("RawGeneric", "ViaDefault", "RawGeneric-ctor.txt");
int actionSite = PointerSite("RawAction", "ViaSignal", "RawAction-ctor.txt");
int requiredSite = PointerSite("RawRequired", "ViaRequired", "RawRequired-ctor.txt");
foreach (string variant in new[] { "Forward", "Interface", "OtherContract", "AbstractContract" })
{
    byte[] image = (byte[])original.Clone();
    if (variant is "Interface" or "OtherContract")
    {
        string contractName = variant == "Interface" ? "IDefault" : "IOther";
        var method = FindOn(contractName, "Step");
        foreach (int site in new[] { defaultSite, genericSite })
            BinaryPrimitives.WriteInt32LittleEndian(image.AsSpan(site), MetadataTokens.GetToken(method));
        BinaryPrimitives.WriteInt32LittleEndian(image.AsSpan(actionSite),
            MetadataTokens.GetToken(FindOn(contractName, "Signal")));
    }
    if (variant == "AbstractContract")
        BinaryPrimitives.WriteInt32LittleEndian(image.AsSpan(requiredSite),
            MetadataTokens.GetToken(FindOn("IRequired", "Run")));
    File.WriteAllBytes(variant + ".dll", image);
    if (variant == "OtherContract") continue;
    var context = new AssemblyLoadContext(variant, isCollectible: true);
    var assembly = context.LoadFromStream(new MemoryStream(image));
    var owner = assembly.GetType("InterfaceSlots", true)!;
    if (variant == "AbstractContract")
    {
        var invoke = owner.GetMethod("RawRequired")!.CreateDelegate<Func<int, int>>();
        foreach (int input in inputs)
        {
            try { invoke(input); }
            catch (BadImageFormatException) { continue; }
            throw new InvalidDataException("The runtime accepted ldftn on an abstract interface declaration");
        }
        context.Unload();
        continue;
    }
    using var output = new StreamWriter(variant + ".tsv");
    foreach (string name in new[] { "RawDefault", "RawGeneric", "RawAction", "RawRequired", "Bound", "OpenAgain",
                                   "InvokeSaved", "NarrowAgain", "DerivedAgain", "ExplicitAgain", "ExplicitClosed",
                                   "CloseAgain", "RejectOther", "StopAndRecover" })
    {
        var invoke = owner.GetMethod(name)!.CreateDelegate<Func<int, int>>();
        output.WriteLine($"InterfaceSlots\t{name}\t" + string.Join("\t", inputs.Select(invoke)));
    }
    context.Unload();
}

// Use the InterfaceImpl mutation from tests/compat/interfaces/Oracle. Keep
// all method bodies identical between the successful and conflicting cases.
int faultSite = PointerSite("FaultingSlot", "ViaDefault", "FaultingSlot-ctor.txt");
var marker = FindType("IMarker");
var chosen = md.GetTypeDefinition(FindType("Chosen"));
var row = chosen.GetInterfaceImplementations().Single(h => md.GetInterfaceImplementation(h).Interface == marker);
int width = md.GetTableRowSize(TableIndex.InterfaceImpl);
if (width != 4) throw new InvalidDataException("Expected small InterfaceImpl indices");
int contract = reader.PEHeaders.MetadataStartOffset + md.GetTableMetadataOffset(TableIndex.InterfaceImpl)
               + (MetadataTokens.GetRowNumber(row) - 1) * width + 2;
foreach (string replacement in new[] { "IMarker", "IRival", "IReabstract" })
{
    byte[] image = (byte[])original.Clone();
    BinaryPrimitives.WriteInt32LittleEndian(image.AsSpan(faultSite), MetadataTokens.GetToken(FindOn("IDefault", "Step")));
    var coded = checked((ushort)(MetadataTokens.GetRowNumber(FindType(replacement)) << 2));
    BinaryPrimitives.WriteUInt16LittleEndian(image.AsSpan(contract), coded);
    File.WriteAllBytes(replacement + ".dll", image);
    var context = new AssemblyLoadContext(replacement, isCollectible: true);
    var assembly = context.LoadFromStream(new MemoryStream(image));
    var owner = assembly.GetType("InterfaceSlots", true)!;
    using var output = new StreamWriter(replacement + ".tsv");
    foreach (string name in new[] { "FaultingSlot", "AfterFault", "CloseFault" })
    {
        var invoke = owner.GetMethod(name)!.CreateDelegate<Func<int, int>>();
        output.WriteLine($"InterfaceSlots\t{name}\t" + string.Join("\t", inputs.Select(invoke)));
    }
    context.Unload();
}
Console.WriteLine(Environment.Version);
