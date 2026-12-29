using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

// Generate concrete TypeDef operands directly. C# normally emits !!0 in a
// generic constrained helper, which would also require generic substitution.
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.Major != 10)
    throw new InvalidOperationException("Expected .NET 10");
var metadata = new MetadataBuilder();
var bodies = new BlobBuilder();
var stream = new MethodBodyStreamEncoder(bodies);
var mvid = new Guid("346cddcc-f2fa-438d-8c77-694aec1ecdda");
StringHandle Name(string name) => metadata.GetOrAddString(name);
metadata.AddModule(0, Name("Counters.dll"), metadata.GetOrAddGuid(mvid), default, default);
metadata.AddAssembly(Name("Counters"), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
var runtime = Assembly.GetExecutingAssembly().GetReferencedAssemblies().Single(a => a.Name == "System.Runtime");
var reference = metadata.AddAssemblyReference(Name(runtime.Name!), runtime.Version!, default,
    metadata.GetOrAddBlob(runtime.GetPublicKeyToken()!), 0, default);
var valueType = metadata.AddTypeReference(reference, Name("System"), Name("ValueType"));
var objectType = metadata.AddTypeReference(reference, Name("System"), Name("Object"));
var instance = metadata.GetOrAddBlob(new byte[] {0x20, 1, 8, 8});
var scalar = metadata.GetOrAddBlob(new byte[] {0, 1, 8, 8});
var integer = metadata.GetOrAddBlob(new byte[] {6, 8});

TypeDefinitionHandle TypeDef(string name, TypeAttributes flags, EntityHandle parent) =>
    metadata.AddTypeDefinition(flags, default, Name(name), parent,
        MetadataTokens.FieldDefinitionHandle(metadata.GetRowCount(TableIndex.Field) + 1),
        MetadataTokens.MethodDefinitionHandle(metadata.GetRowCount(TableIndex.MethodDef) + 1));

MethodDefinitionHandle Method(string name, MethodAttributes flags, InstructionEncoder il,
                              StandaloneSignatureHandle locals = default)
{
    il.OpCode(ILOpCode.Ret);
    return metadata.AddMethodDefinition(flags | MethodAttributes.HideBySig, MethodImplAttributes.IL,
        Name(name), flags.HasFlag(MethodAttributes.Static) ? scalar : instance,
        stream.AddMethodBody(il, 4, locals, MethodBodyAttributes.InitLocals), MetadataTokens.ParameterHandle(1));
}

TypeDef("<Module>", 0, default);
var counter = TypeDef("ICounter", TypeAttributes.Public | TypeAttributes.Interface | TypeAttributes.Abstract, default);
const MethodAttributes slot = MethodAttributes.Virtual | MethodAttributes.NewSlot;
var fallback = new InstructionEncoder(new BlobBuilder());
fallback.LoadArgument(1);
fallback.LoadConstantI4(53);
fallback.OpCode(ILOpCode.Add);
var step = Method("Step", MethodAttributes.Public | slot, fallback);
// Two interface calls on the same box. The second reads the first one's
// updated value. Neither may write back to the caller's original local.
var twice = new InstructionEncoder(new BlobBuilder());
twice.LoadArgument(0);
twice.LoadArgument(1);
twice.OpCode(ILOpCode.Callvirt);
twice.Token(step);
twice.LoadArgument(0);
twice.LoadConstantI4(0);
twice.OpCode(ILOpCode.Callvirt);
twice.Token(step);
twice.OpCode(ILOpCode.Add);
var callback = Method("Twice", MethodAttributes.Public | slot, twice);
var entries = new List<(string Name, TypeDefinitionHandle Type, FieldDefinitionHandle Field,
                        MethodDefinitionHandle Target)>();
foreach (string name in new[] { "Implicit", "Fallback", "Explicit" })
{
    var type = TypeDef(name + "Counter", TypeAttributes.Public | TypeAttributes.SequentialLayout |
        TypeAttributes.Sealed, valueType);
    metadata.AddInterfaceImplementation(type, counter);
    var field = metadata.AddFieldDefinition(FieldAttributes.Public, Name("Value"), integer);
    entries.Add((name, type, field, step));
    if (name == "Fallback")
        continue;
    entries.Add((name == "Implicit" ? "Callback" : "CallbackExplicit", type, field, callback));

    // Return the old field while mutating this.Value. The caller observes
    // the mutation only if the address denotes its original local.
    var il = new InstructionEncoder(new BlobBuilder());
    il.LoadArgument(0);
    il.OpCode(ILOpCode.Ldfld);
    il.Token(field);
    il.LoadArgument(0);
    il.LoadArgument(0);
    il.OpCode(ILOpCode.Ldfld);
    il.Token(field);
    il.LoadArgument(1);
    il.OpCode(name == "Implicit" ? ILOpCode.Add : ILOpCode.Sub);
    il.OpCode(ILOpCode.Stfld);
    il.Token(field);
    const MethodAttributes flags = slot | MethodAttributes.Final;
    if (name == "Implicit")
        Method("Step", flags | MethodAttributes.Public, il);
    else
        metadata.AddMethodImplementation(type, Method("ICounter.Step", flags | MethodAttributes.Private, il), step);
}

TypeDef("CounterCases", TypeAttributes.Public | TypeAttributes.Sealed | TypeAttributes.Abstract, objectType);
foreach (var entry in entries)
{
    var locals = new BlobBuilder();
    new BlobEncoder(locals).LocalVariableSignature(1).AddVariable().Type().Type(entry.Type, true);
    var signature = metadata.AddStandaloneSignature(metadata.GetOrAddBlob(locals));
    var il = new InstructionEncoder(new BlobBuilder());
    il.LoadLocalAddress(0);
    il.OpCode(ILOpCode.Initobj);
    il.Token(entry.Type);
    il.LoadLocalAddress(0);
    il.LoadConstantI4(17);
    il.OpCode(ILOpCode.Stfld);
    il.Token(entry.Field);
    il.LoadLocalAddress(0);
    il.LoadArgument(0);
    il.OpCode(ILOpCode.Constrained);
    il.Token(entry.Type);
    il.OpCode(ILOpCode.Callvirt);
    il.Token(entry.Target);
    il.LoadConstantI4(3);
    il.OpCode(ILOpCode.Mul);
    il.LoadLocalAddress(0);
    il.OpCode(ILOpCode.Ldfld);
    il.Token(entry.Field);
    il.OpCode(ILOpCode.Add);
    Method(entry.Name, MethodAttributes.Static | MethodAttributes.Public, il, signature);
}

var pe = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(metadata),
    bodies, deterministicIdProvider: _ => new BlobContentId(mvid, 0));
var output = new BlobBuilder();
pe.Serialize(output);
byte[] image = output.ToArray();
File.WriteAllBytes("Counters.dll", image);
var cases = Assembly.Load(image).GetType("CounterCases", true)!;
foreach (var entry in entries)
{
    var body = cases.GetMethod(entry.Name)!.GetMethodBody()!;
    var il = body.GetILAsByteArray()!;
    if (body.LocalVariables.Count != 1 || body.LocalVariables[0].LocalType.MetadataToken != MetadataTokens.GetToken(entry.Type) ||
        il.Length < 31 || il[0x14] != 0xfe || il[0x15] != 0x16 ||
        BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(0x16)) != MetadataTokens.GetToken(entry.Type) ||
        il[0x1a] != 0x6f || BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(0x1b)) != MetadataTokens.GetToken(entry.Target))
        throw new InvalidDataException($"Unexpected closed constrained call in {entry.Name}");
}
using var writer = new StreamWriter("counters.txt");
foreach (int input in new[] { int.MinValue, -1000, -1, 0, 1, 42, int.MaxValue })
{
    foreach (var entry in entries)
    {
        var invoke = cases.GetMethod(entry.Name)!.CreateDelegate<Func<int, int>>();
        int actual = invoke(input);
        int expected = unchecked(entry.Name switch
        {
            "Implicit" => 68 + input,
            "Explicit" => 68 - input,
            "Callback" => 3 * (34 + input) + 17,
            "CallbackExplicit" => 3 * (34 - input) + 17,
            _ => 3 * (input + 53) + 17
        });
        if (actual != expected)
            throw new InvalidOperationException($"{entry.Name}({input}) gave {actual} instead of {expected}");
        writer.WriteLine($"{entry.Name} {input} {actual}");
    }
}
var conflicts = Conflicts.Run();
var generic = GenericReference.Run();
Console.WriteLine(Environment.Version);
Console.WriteLine($"direct=14 boxed=21 {conflicts} {generic}");
