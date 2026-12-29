using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
const string owner = "ExceptionRefs";
const string compiler = "System.Runtime.CompilerServices";
const string serialization = "System.Runtime.Serialization";
var md = new MetadataBuilder();
var code = new BlobBuilder();
var bodies = new MethodBodyStreamEncoder(code);
var id = new Guid("514c674e-d348-4bee-aa7e-ecc41f74766a");
StringHandle Name(string text) => md.GetOrAddString(text);
md.AddModule(0, Name(owner + ".dll"), md.GetOrAddGuid(id), default, default);
md.AddAssembly(Name(owner), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
var key = md.GetOrAddBlob(Convert.FromHexString("B03F5F7F11D50A3A"));
var runtime = md.AddAssemblyReference(Name("System.Runtime"), new Version(10, 0, 0, 0), default, key, 0, default);
var formatters = md.AddAssemblyReference(Name("System.Runtime.Serialization.Formatters"),
    new Version(8, 1, 0, 0), default, key, 0, default);
TypeReferenceHandle TypeRef(string name, string ns = "System") =>
    md.AddTypeReference(runtime, Name(ns), Name(name));
byte Ref(TypeReferenceHandle type) => checked((byte)CodedIndex.TypeDefOrRef(type));
MemberReferenceHandle Member(TypeReferenceHandle type, string name, params byte[] sig) =>
    md.AddMemberReference(type, Name(name), md.GetOrAddBlob(sig));

var obj = TypeRef("Object");
var i32 = TypeRef("Int32");
var error = TypeRef("Exception");
var info = TypeRef("SerializationInfo", serialization);
var context = TypeRef("StreamingContext", serialization);
var converter = md.AddTypeReference(formatters, Name(serialization), Name("FormatterConverter"));
var runtimeType = TypeRef("Type");
var getType = Member(TypeRef("TypedReference"), "GetTargetType", 0, 1, 0x12, Ref(runtimeType), 0x16);
var converterCtor = Member(converter, ".ctor", 0x20, 0, 1);
var infoCtor = Member(info, ".ctor", 0x20, 2, 1, 0x12, Ref(runtimeType), 0x12, Ref(TypeRef("IFormatterConverter", serialization)));
var count = Member(info, "get_MemberCount", 0x20, 0, 8);
var read = Member(info, "GetInt32", 0x20, 1, 8, 0x0e);
var length = Member(TypeRef("String"), "get_Length", 0x20, 0, 8);
var locals = md.AddStandaloneSignature(md.GetOrAddBlob(new byte[] { 7, 2, 0x12, Ref(info), 0x11, Ref(context) }));
var fields = MetadataTokens.FieldDefinitionHandle(1);
var methods = MetadataTokens.MethodDefinitionHandle(1);
md.AddTypeDefinition(0, default, Name("<Module>"), default, fields, methods);
md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
    default, Name(owner), obj, fields, methods);
var entries = new List<(string Name, int Offset, int Token, string Type, string Method)>();

// Force the sealed override's MemberRef to appear in the actual callvirt.
// Roslyn normally emits a reference to the virtual slot on System.Exception.
void Define(string entry, TypeReferenceHandle parent, string typeName, bool message = false)
{
    var il = new InstructionEncoder(new BlobBuilder());
    void Emit(ILOpCode op, EntityHandle token) { il.OpCode(op); il.Token(token); }
    if (!message)
    {
        il.LoadArgumentAddress(0);
        Emit(ILOpCode.Mkrefany, i32);
        il.Call(getType);
        Emit(ILOpCode.Newobj, converterCtor);
        Emit(ILOpCode.Newobj, infoCtor);
        il.StoreLocal(0);
        il.LoadLocalAddress(1);
        Emit(ILOpCode.Initobj, context);
    }
    if (typeName == "System.TypeInitializationException")
    {
        il.LoadString(md.GetOrAddUserString("lookup"));
        il.OpCode(ILOpCode.Ldnull);
        Emit(ILOpCode.Newobj, Member(parent, ".ctor", 0x20, 2, 1, 0x0e, 0x12, Ref(error)));
    }
    else
    {
        il.LoadArgument(0);
        Emit(ILOpCode.Box, i32);
        Emit(ILOpCode.Newobj, Member(parent, ".ctor", 0x20, 1, 1, 0x1c));
    }
    if (!message)
    {
        il.LoadLocal(0);
        il.LoadLocal(1);
    }
    string operation = message ? "get_Message" : "GetObjectData";
    var target = message
        ? Member(parent, operation, 0x20, 0, 0x0e)
        : Member(parent, operation, 0x20, 2, 1, 0x12, Ref(info), 0x11, Ref(context));
    entries.Add((entry, il.Offset, MetadataTokens.GetToken(target), typeName, operation));
    Emit(ILOpCode.Callvirt, target);
    if (message)
    {
        Emit(ILOpCode.Callvirt, length);
    }
    else
    {
        il.LoadLocal(0);
        Emit(ILOpCode.Callvirt, count);
        il.LoadLocal(0);
        il.LoadString(md.GetOrAddUserString("HResult"));
        Emit(ILOpCode.Callvirt, read);
        il.OpCode(ILOpCode.Xor);
        il.LoadArgument(0);
        il.OpCode(ILOpCode.Xor);
    }
    il.OpCode(ILOpCode.Ret);
    md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
        Name(entry), md.GetOrAddBlob(new byte[] { 0, 1, 8, 8 }),
        bodies.AddMethodBody(il, 4, locals, MethodBodyAttributes.InitLocals), MetadataTokens.ParameterHandle(1));
}
var switched = TypeRef("SwitchExpressionException", compiler);
Define("TypeInitialization", TypeRef("TypeInitializationException"), "System.TypeInitializationException");
Define("RuntimeWrapped", TypeRef("RuntimeWrappedException", compiler), compiler + ".RuntimeWrappedException");
Define("SwitchSerialize", switched, compiler + ".SwitchExpressionException");
Define("SwitchMessage", switched, compiler + ".SwitchExpressionException", message: true);

var pe = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(md),
    code, deterministicIdProvider: _ => new BlobContentId(id, 0));
var output = new BlobBuilder();
pe.Serialize(output);
byte[] image = output.ToArray();
File.WriteAllBytes(owner + ".dll", image);
var fixture = Assembly.Load(image).GetType(owner, true)!;
using var rows = new StreamWriter("cases.tsv");
using var sites = new StreamWriter("sites.tsv");
var declared = new HashSet<(Type, string)>();
foreach (var entry in entries)
{
    var method = fixture.GetMethod(entry.Name)!;
    var il = method.GetMethodBody()!.GetILAsByteArray()!;
    int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(entry.Offset + 1));
    var target = (MethodInfo)method.Module.ResolveMethod(token)!;
    var declaring = target.DeclaringType!;
    if (il[entry.Offset] != 0x6f || token != entry.Token || token >> 24 != 10 ||
        declaring.FullName != entry.Type || target.Name != entry.Method || !target.IsPublic ||
        !target.IsVirtual || !declaring.IsSealed || target.IsStatic || !declared.Add((declaring, entry.Method)))
        throw new InvalidDataException(entry.Name);
    var call = method.CreateDelegate<Func<int, int>>();
    var values = new[] { 0, 1, -1, int.MinValue, int.MaxValue }.Select(call);
    rows.WriteLine($"{owner}\t{entry.Name}\t{string.Join("\t", values)}");
    sites.WriteLine($"{owner}::{entry.Name}\tIL_{entry.Offset:X4}\t6F\t{token:X8}\t" +
                    $"{owner}::{entry.Name}\t{method.MetadataToken:X8}");
}
Console.WriteLine($"{Environment.Version} {declared.Count}");
