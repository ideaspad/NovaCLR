using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
var metadata = new MetadataBuilder();
var bodies = new BlobBuilder();
var stream = new MethodBodyStreamEncoder(bodies);
var id = new Guid("e45d4615-0f2e-4615-811e-7fa3ae61dc55");
StringHandle Name(string text) => metadata.GetOrAddString(text);
metadata.AddModule(0, Name("ObjectRefs.dll"), metadata.GetOrAddGuid(id), default, default);
metadata.AddAssembly(Name("ObjectRefs"), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
var runtime = metadata.AddAssemblyReference(Name("System.Runtime"), new Version(10, 0, 0, 0),
    default, metadata.GetOrAddBlob(Convert.FromHexString("B03F5F7F11D50A3A")), 0, default);
var obj = metadata.AddTypeReference(runtime, Name("System"), Name("Object"));
var i32 = metadata.AddTypeReference(runtime, Name("System"), Name("Int32"));
var fields = MetadataTokens.FieldDefinitionHandle(1);
var methods = MetadataTokens.MethodDefinitionHandle(1);
metadata.AddTypeDefinition(0, default, Name("<Module>"), default, fields, methods);
metadata.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
    default, Name("ObjectRefs"), obj, fields, methods);
var scalar = metadata.GetOrAddBlob(new byte[] { 0, 1, 8, 8 });
var signature = metadata.GetOrAddBlob(new byte[] { 0, 2, 2, 0x1c, 0x1c });
var target = metadata.AddMemberReference(obj, Name("ReferenceEquals"), signature);

// C# may lower ReferenceEquals to a comparison. Emit an explicit MemberRef
// call in every body, with the two references already on the evaluation stack.
void Define(string name, Action<InstructionEncoder> operands)
{
    var il = new InstructionEncoder(new BlobBuilder(), new ControlFlowBuilder());
    operands(il);
    il.Call(target);
    il.OpCode(ILOpCode.Ret);
    metadata.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static,
        MethodImplAttributes.IL, Name(name), scalar, stream.AddMethodBody(il, maxStack: 3),
        MetadataTokens.ParameterHandle(1));
}

void Box(InstructionEncoder il)
{
    il.LoadArgument(0);
    il.OpCode(ILOpCode.Box);
    il.Token(i32);
}

void EmptyArray(InstructionEncoder il)
{
    il.LoadConstantI4(0);
    il.OpCode(ILOpCode.Newarr);
    il.Token(i32);
}

Define("BothNull", il => { il.OpCode(ILOpCode.Ldnull); il.OpCode(ILOpCode.Ldnull); });
Define("NullLeft", il => { il.OpCode(ILOpCode.Ldnull); Box(il); });
Define("NullRight", il => { Box(il); il.OpCode(ILOpCode.Ldnull); });
Define("Alias", il => { Box(il); il.OpCode(ILOpCode.Dup); });
Define("EqualValueBoxes", il => { Box(il); Box(il); });
Define("FreshArrays", il => { EmptyArray(il); EmptyArray(il); });
Define("RepeatedLiteral", il =>
{
    var text = metadata.GetOrAddUserString("same");
    il.LoadString(text);
    il.LoadString(text);
});
Define("ConditionalAlias", il =>
{
    Box(il);
    il.OpCode(ILOpCode.Dup);
    il.LoadArgument(0);
    var done = il.DefineLabel();
    il.Branch(ILOpCode.Brfalse_s, done);
    il.OpCode(ILOpCode.Pop);
    Box(il);
    il.MarkLabel(done);
});

var pe = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(metadata),
    bodies, deterministicIdProvider: _ => new BlobContentId(id, 0));
var output = new BlobBuilder();
pe.Serialize(output);
var image = output.ToArray();
File.WriteAllBytes("ObjectRefs.dll", image);

using var reader = new PEReader(new MemoryStream(image));
var md = reader.GetMetadataReader();
var member = md.GetMemberReference(md.MemberReferences.Single());
var owner = md.GetTypeReference((TypeReferenceHandle)member.Parent);
var assembly = md.GetAssemblyReference((AssemblyReferenceHandle)owner.ResolutionScope);
if (md.GetString(assembly.Name) != "System.Runtime" || assembly.Version != new Version(10, 0, 0, 0) ||
    Convert.ToHexString(md.GetBlobBytes(assembly.PublicKeyOrToken)) != "B03F5F7F11D50A3A" ||
    md.GetString(owner.Namespace) != "System" || md.GetString(owner.Name) != "Object" ||
    md.GetString(member.Name) != "ReferenceEquals" ||
    Convert.ToHexString(md.GetBlobBytes(member.Signature)) != "0002021C1C")
    throw new InvalidDataException("Wrong Object.ReferenceEquals identity");

// Keep the same argument count and evaluation stack width, changing only
// Boolean to Int32. A binder that accepts normalized stack types would miss it.
int blob = reader.PEHeaders.MetadataStartOffset + md.GetHeapMetadataOffset(HeapIndex.Blob)
    + MetadataTokens.GetHeapOffset(member.Signature);
byte[] wrong = (byte[])image.Clone();
if (wrong[blob] != 5 || wrong[blob + 3] != 2) throw new InvalidDataException("Unexpected blob");
wrong[blob + 3] = 8;
File.WriteAllBytes("wrong.dll", wrong);

var type = Assembly.Load(image).GetType("ObjectRefs", true)!;
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
using var sites = File.CreateText("sites.tsv");
using var cases = File.CreateText("cases.tsv");
foreach (var handle in md.MethodDefinitions)
{
    var method = md.GetMethodDefinition(handle);
    string name = md.GetString(method.Name);
    var il = reader.GetMethodBody(method.RelativeVirtualAddress).GetILBytes()!;
    int site = il.Length - 6;
    int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(site + 1));
    if (il[site] != 0x28 || token != MetadataTokens.GetToken(target) || il[^1] != 0x2a)
        throw new InvalidDataException("Missing explicit call in " + name);
    string caller = "ObjectRefs::" + name;
    sites.WriteLine($"{caller}\tIL_{site:X4}\t28\t{token:X8}\t{caller}\t{MetadataTokens.GetToken(handle):X8}");
    var invoke = type.GetMethod(name)!.CreateDelegate<Func<int, int>>();
    cases.WriteLine($"ObjectRefs\t{name}\t{string.Join("\t", inputs.Select(invoke))}");
}
Console.WriteLine($"{Environment.Version} {md.MethodDefinitions.Count}");
