using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
const string owner = "DecimalRefs";
var md = new MetadataBuilder();
StringHandle Name(string value) => md.GetOrAddString(value);
var code = new BlobBuilder();
var bodies = new MethodBodyStreamEncoder(code);
var guid = new Guid("f5c765ba-3454-4168-a68a-dba91eb87b61");
md.AddModule(0, Name(owner + ".dll"), md.GetOrAddGuid(guid), default, default);
md.AddAssembly(Name(owner), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
var runtime = md.AddAssemblyReference(Name("System.Runtime"), new Version(10, 0, 0, 0), default,
    md.GetOrAddBlob(Convert.FromHexString("B03F5F7F11D50A3A")), 0, default);
var root = md.AddTypeReference(runtime, Name("System"), Name("Object"));
var dec = md.AddTypeReference(runtime, Name("System"), Name("Decimal"));
byte encoded = checked((byte)CodedIndex.TypeDefOrRef(dec));
var get = md.AddMemberReference(dec, Name("GetBits"), md.GetOrAddBlob(new byte[] { 0, 1, 0x1d, 8, 0x11, encoded }));
var first = MetadataTokens.MethodDefinitionHandle(1);
var fields = MetadataTokens.FieldDefinitionHandle(1);
md.AddTypeDefinition(0, default, Name("<Module>"), default, fields, first);
md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Sealed | TypeAttributes.Abstract,
    default, Name(owner), root, fields, first);
var local = md.AddStandaloneSignature(md.GetOrAddBlob(new byte[] { 7, 1, 0x1d, 8 }));
string[] names = ["Zero", "One", "MinusOne", "MaxValue", "MinValue"];
foreach (var name in names)
{
    // C# can fold decimal literals into constructor calls. Emit the field access itself.
    var field = md.AddMemberReference(dec, Name(name), md.GetOrAddBlob(new byte[] { 6, 0x11, encoded }));
    var il = new InstructionEncoder(new BlobBuilder());
    il.OpCode(ILOpCode.Ldsfld);
    il.Token(field);
    il.Call(get);
    il.StoreLocal(0);
    il.LoadArgument(0);
    for (int i = 0; i < 4; i++)
    {
        il.LoadConstantI4(31);
        il.OpCode(ILOpCode.Mul);
        il.LoadLocal(0);
        il.LoadConstantI4(i);
        il.OpCode(ILOpCode.Ldelem_i4);
        il.OpCode(ILOpCode.Add);
    }
    il.OpCode(ILOpCode.Ret);
    md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
        Name(name), md.GetOrAddBlob(new byte[] { 0, 1, 8, 8 }),
        bodies.AddMethodBody(il, 4, local, MethodBodyAttributes.InitLocals), MetadataTokens.ParameterHandle(1));
}

var pe = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(md), code,
    deterministicIdProvider: _ => new BlobContentId(guid, 0));
var output = new BlobBuilder();
pe.Serialize(output);
var image = output.ToArray();
File.WriteAllBytes(owner + ".dll", image);
var fixture = Assembly.Load(image).GetType(owner, true)!;
using var rows = new StreamWriter("cases.tsv");
using var sites = new StreamWriter("sites.tsv");
foreach (var name in names)
{
    var method = fixture.GetMethod(name)!;
    var bytes = method.GetMethodBody()!.GetILAsByteArray()!;
    int token = BinaryPrimitives.ReadInt32LittleEndian(bytes.AsSpan(1));
    var field = method.Module.ResolveField(token)!;
    if (bytes[0] != 0x7e || field.Name != name || field.DeclaringType != typeof(decimal) ||
        field.FieldType != typeof(decimal) || !field.IsPublic || !field.IsStatic || !field.IsInitOnly)
        throw new InvalidDataException(name);
    sites.WriteLine($"{owner}::{name}\tIL_0000\t7E\t{token:X8}\t{owner}::{name}\t{method.MetadataToken:X8}");
    var call = method.CreateDelegate<Func<int, int>>();
    var values = new[] { 0, 1, -1, int.MinValue, int.MaxValue }.Select(call);
    rows.WriteLine($"{owner}\t{name}\t{string.Join("\t", values)}");
}
Console.WriteLine($"{Environment.Version} {names.Length}");
