using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
var metadata = new MetadataBuilder();
var code = new BlobBuilder();
var stream = new MethodBodyStreamEncoder(code);
StringHandle Name(string value) => metadata.GetOrAddString(value);
BlobHandle Signature(params byte[] value) => metadata.GetOrAddBlob(value);

metadata.AddModule(0, Name("Fields.dll"),
    metadata.GetOrAddGuid(new Guid("73a68007-0855-4c40-873a-b6bb2c1d4db1")), default, default);
metadata.AddAssembly(Name("Fields"), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.Sha256);
var key = metadata.GetOrAddBlob(Convert.FromHexString("B03F5F7F11D50A3A"));
AssemblyReferenceHandle Runtime(int version) =>
    metadata.AddAssemblyReference(Name("System.Runtime"), new Version(version, 0, 0, 0), default, key, 0, default);
var runtime = Runtime(10);
var previous = Runtime(9);
TypeReferenceHandle TypeRef(string name, string ns = "System.Runtime.CompilerServices", bool old = false) =>
    metadata.AddTypeReference(old ? previous : runtime, Name(ns), Name(name));
byte Ref(TypeReferenceHandle type) => checked((byte)CodedIndex.TypeDefOrRef(type));

var obj = TypeRef("Object", "System");
var impl = TypeRef("MethodImplAttribute");
var context = TypeRef("NullableContextAttribute");
var options = TypeRef("MethodImplOptions");
var codeType = TypeRef("MethodCodeType");
var fake = TypeRef("MethodImplAttribute", old: true);
var first = MetadataTokens.MethodDefinitionHandle(1);
var field = MetadataTokens.FieldDefinitionHandle(1);
metadata.AddTypeDefinition(0, default, Name("<Module>"), default, field, first);
metadata.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
    default, Name("Tests"), obj, field, first);
var ctor = metadata.AddMemberReference(impl, Name(".ctor"), Signature(0x20, 0, 1));
var readOnlyCtor = metadata.AddMemberReference(context, Name(".ctor"), Signature(0x20, 1, 1, 5));
var rejected = new List<string>();

void Emit(string name, TypeReferenceHandle owner, string member, byte[] signature, bool readOnlyReceiver = false,
          ILOpCode op = ILOpCode.Stfld, bool isVolatile = false)
{
    var token = metadata.AddMemberReference(owner, Name(member), Signature(signature));
    var il = new InstructionEncoder(new BlobBuilder());
    if (readOnlyReceiver) il.LoadConstantI4(0);
    il.OpCode(ILOpCode.Newobj);
    il.Token(readOnlyReceiver ? readOnlyCtor : ctor);
    il.OpCode(ILOpCode.Dup);
    if (op != ILOpCode.Ldflda) il.LoadArgument(0);
    if (isVolatile) il.OpCode(ILOpCode.Volatile);
    il.OpCode(op);
    il.Token(token);
    if (op == ILOpCode.Ldflda || op == ILOpCode.Stsfld) il.OpCode(ILOpCode.Pop);
    il.OpCode(ILOpCode.Ldfld);
    il.Token(token);
    il.OpCode(ILOpCode.Ret);
    metadata.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
        Name(name), Signature(0, 1, 8, 8), stream.AddMethodBody(il, 3), MetadataTokens.ParameterHandle(1));
    if (name != "Correct") rejected.Add(name);
}

byte[] sig = [6, 17, Ref(codeType)];
Emit("Correct", impl, "MethodCodeType", sig);
Emit("ReadOnly", context, "Flag", [6, 5], true);
Emit("WrongReceiver", impl, "MethodCodeType", sig, true);
Emit("WrongType", impl, "MethodCodeType", [6, 17, Ref(options)]);
Emit("WrongVersion", fake, "MethodCodeType", sig);
Emit("Primitive", impl, "MethodCodeType", [6, 8]);
Emit("FieldCase", impl, "methodCodeType", sig);
Emit("Trailing", impl, "MethodCodeType", [6, 17, Ref(codeType), 0]);
Emit("Static", impl, "MethodCodeType", sig, op: ILOpCode.Stsfld);
Emit("Address", impl, "MethodCodeType", sig, op: ILOpCode.Ldflda);
Emit("Volatile", impl, "MethodCodeType", sig, isVolatile: true);

var pe = new ManagedPEBuilder(new PEHeaderBuilder(imageCharacteristics: Characteristics.ExecutableImage | Characteristics.Dll),
    new MetadataRootBuilder(metadata), code, flags: CorFlags.ILOnly);
var buf = new BlobBuilder();
pe.Serialize(buf);
var bytes = buf.ToArray();
File.WriteAllBytes("Fields.dll", bytes);
// The reference runtime executes only the well-formed read/write pair.
var correct = Assembly.Load(bytes).GetType("Tests")!.GetMethod("Correct")!.CreateDelegate<Func<int, int>>();
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
File.WriteAllText("good.tsv", $"Tests\tCorrect\t{string.Join("\t", inputs.Select(correct))}\n");
File.WriteAllLines("bad.tsv", rejected.Select(name => $"Tests\t{name}\t0\t0\t0\t0\t0"));
