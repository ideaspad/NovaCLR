using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
const string owner = "DecimalOperatorRefs";
var md = new MetadataBuilder();
StringHandle Name(string value) => md.GetOrAddString(value);
var code = new BlobBuilder();
var bodies = new MethodBodyStreamEncoder(code);
var guid = new Guid("826c65d6-293d-45da-a55e-ca0c793d461f");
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
var ctor = md.AddMemberReference(dec, Name(".ctor"), md.GetOrAddBlob(new byte[] { 0x20, 1, 1, 8 }));
var targets = new (string Name, byte Tag, ILOpCode Conversion, Type Type)[]
{
    ("FromByte", 5, ILOpCode.Conv_u1, typeof(byte)),
    ("FromChar", 3, ILOpCode.Conv_u2, typeof(char)),
    ("FromInt16", 6, ILOpCode.Conv_i2, typeof(short)),
    ("FromInt64", 10, ILOpCode.Conv_i8, typeof(long)),
    ("FromSByte", 4, ILOpCode.Conv_i1, typeof(sbyte)),
    ("FromUInt16", 7, ILOpCode.Conv_u2, typeof(ushort)),
    ("FromUInt32", 9, ILOpCode.Conv_u4, typeof(uint)),
    ("FromUInt64", 11, ILOpCode.Conv_i8, typeof(ulong)),
    ("UnaryPlus", 0x11, ILOpCode.Newobj, typeof(decimal))
};
foreach (var (name, tag, conversion, type) in targets)
{
    // Preserve the exact parameter type even where C# would first widen it to Int32.
    bool plus = type == typeof(decimal);
    byte[] signature = plus ? [0, 1, 0x11, encoded, 0x11, encoded] : [0, 1, 0x11, encoded, tag];
    var target = md.AddMemberReference(dec, Name(plus ? "op_UnaryPlus" : "op_Implicit"), md.GetOrAddBlob(signature));
    var il = new InstructionEncoder(new BlobBuilder());
    il.LoadArgument(0);
    il.OpCode(conversion);
    if (plus) il.Token(ctor);
    il.Call(target);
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
using var frames = new StreamWriter("frames.tsv");
File.WriteAllText("runtime.txt", Path.GetDirectoryName(typeof(decimal).Assembly.Location)!);
foreach (var (name, _, _, type) in targets)
{
    var method = fixture.GetMethod(name)!;
    var bytes = method.GetMethodBody()!.GetILAsByteArray()!;
    bool plus = type == typeof(decimal);
    int offset = plus ? 6 : 2;
    int token = BinaryPrimitives.ReadInt32LittleEndian(bytes.AsSpan(offset + 1));
    var op = (MethodInfo)method.Module.ResolveMethod(token)!;
    if (bytes[offset] != 0x28 || op.DeclaringType != typeof(decimal) || !op.IsPublic || !op.IsStatic ||
        op.Name != (plus ? "op_UnaryPlus" : "op_Implicit") || op.ReturnType != typeof(decimal) ||
        op.GetParameters().Single().ParameterType != type)
        throw new InvalidDataException(name);
    sites.WriteLine($"{owner}::{name}\tIL_{offset:X4}\t28\t{token:X8}\t{owner}::{name}\t{method.MetadataToken:X8}");
    if (!plus)
    {
        // Derive the nested constructor from the implementation's newobj, not
        // from the caller's argument width or a numeric conversion table.
        var body = op.GetMethodBody()!.GetILAsByteArray()!;
        if (body.Length < 7 || body[1] != 0x73) throw new InvalidDataException(name);
        int nested = BinaryPrimitives.ReadInt32LittleEndian(body.AsSpan(2));
        var child = op.Module.ResolveMethod(nested)!;
        if (!child.IsConstructor || child.DeclaringType != typeof(decimal) ||
            child.GetParameters().Length != 1 || child.MetadataToken != nested)
            throw new InvalidDataException(name);
        frames.WriteLine($"{owner}::{name}\t{op.MetadataToken:X8}\tIL_0001\t{nested:X8}");
    }
    var call = method.CreateDelegate<Func<int, int>>();
    var values = new[] { 0, 1, -1, int.MinValue, int.MaxValue }.Select(call);
    rows.WriteLine($"{owner}\t{name}\t{string.Join("\t", values)}");
}
Console.WriteLine($"{Environment.Version} {targets.Length}");
