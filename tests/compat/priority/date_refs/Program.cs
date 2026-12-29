using System.Buffers.Binary;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.CompilerServices;

var md = new MetadataBuilder();
var code = new BlobBuilder();
var bodies = new MethodBodyStreamEncoder(code);
var id = new Guid("98109df8-8c43-4fa0-bc34-80290ce7b79f");
StringHandle Name(string name) => md.GetOrAddString(name);
BlobHandle Sig(params byte[] bytes) => md.GetOrAddBlob(bytes);
md.AddModule(0, Name("DateRefs.dll"), md.GetOrAddGuid(id), default, default);
md.AddAssembly(Name("DateRefs"), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
var runtime = md.AddAssemblyReference(Name("System.Runtime"), new Version(10, 0, 0, 0), default,
    md.GetOrAddBlob(Convert.FromHexString("B03F5F7F11D50A3A")), 0, default);
var obj = md.AddTypeReference(runtime, Name("System"), Name("Object"));
var services = Name("System.Runtime.CompilerServices");
var date = md.AddTypeReference(runtime, services, Name("DateTimeConstantAttribute"));
var parent = md.AddTypeReference(runtime, services, Name("CustomConstantAttribute"));
var field = MetadataTokens.FieldDefinitionHandle(1);
var method = MetadataTokens.MethodDefinitionHandle(1);
md.AddTypeDefinition(0, default, Name("<Module>"), default, field, method);
md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed, default,
    Name("DateRefs"), obj, field, method);
var get = md.AddMemberReference(date, Name("get_Value"), Sig(0x20, 0, 0x1c));
var ctor = md.AddMemberReference(date, Name(".ctor"), Sig(0x20, 1, 1, 0x0a));
var slot = md.AddMemberReference(parent, Name("get_Value"), Sig(0x20, 0, 0x1c));
var equal = md.AddMemberReference(obj, Name("Equals"), Sig(0, 2, 2, 0x1c, 0x1c));
var il = new InstructionEncoder(new BlobBuilder());
void Construct()
{
    il.LoadArgument(0);
    il.OpCode(ILOpCode.Conv_u8);
    il.OpCode(ILOpCode.Newobj);
    il.Token(ctor);
}
Construct();
il.Call(get);
Construct();
il.OpCode(ILOpCode.Callvirt);
il.Token(slot);
il.Call(equal);
il.OpCode(ILOpCode.Ret);
md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL, Name("Ticks"),
    Sig(0, 1, 8, 8), bodies.AddMethodBody(il, 2), MetadataTokens.ParameterHandle(1));
var pe = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(md),
    code, deterministicIdProvider: _ => new BlobContentId(id, 0));
var output = new BlobBuilder();
pe.Serialize(output);
byte[] image = output.ToArray();
File.WriteAllBytes("DateRefs.dll", image);
var entry = Assembly.Load(image).GetType("DateRefs", true)!.GetMethod("Ticks")!;
byte[] body = entry.GetMethodBody()!.GetILAsByteArray()!;
int token = BinaryPrimitives.ReadInt32LittleEndian(body.AsSpan(8));
var target = (MethodInfo)entry.Module.ResolveMethod(token)!;
if (body[7] != 0x28 || token != 0x0a000001 || entry.MetadataToken != 0x06000001 ||
    target.DeclaringType != typeof(DateTimeConstantAttribute) || target.Name != "get_Value" ||
    !target.IsPublic || target.IsStatic || target.ReturnType != typeof(object) ||
    target.GetParameters().Length != 0)
    throw new InvalidDataException("date constant override signature mismatch");
var call = entry.CreateDelegate<Func<int, int>>();
var values = new[] { 0, 1, -1, int.MinValue, int.MaxValue }.Select(call).ToArray();
if (values.Any(x => x != 1)) throw new InvalidDataException("date value or equality mismatch");
File.WriteAllText("cases.tsv", $"DateRefs\tTicks\t{string.Join("\t", values)}\n");
File.WriteAllText("sites.tsv", $"DateRefs::Ticks\tIL_0007\t28\t{token:X8}\tDateRefs::Ticks\t{entry.MetadataToken:X8}\n");
Console.WriteLine($"{Environment.Version} 1");
