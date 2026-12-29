using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
const string owner = "AttributeRefs";
var md = new MetadataBuilder();
var code = new BlobBuilder();
var bodies = new MethodBodyStreamEncoder(code);
var id = new Guid("00ae5dd0-0354-453d-8914-f4dc18005729");
StringHandle Name(string text) => md.GetOrAddString(text);
md.AddModule(0, Name(owner + ".dll"), md.GetOrAddGuid(id), default, default);
md.AddAssembly(Name(owner), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
var key = md.GetOrAddBlob(Convert.FromHexString("B03F5F7F11D50A3A"));
var runtime = md.AddAssemblyReference(Name("System.Runtime"), new Version(10, 0, 0, 0), default, key, 0, default);
var components = md.AddAssemblyReference(Name("System.ComponentModel.TypeConverter"),
    new Version(10, 0, 0, 0), default, key, 0, default);
TypeReferenceHandle TypeRef(string name, string ns = "System") =>
    md.AddTypeReference(runtime, Name(ns), Name(name));
byte Ref(TypeReferenceHandle type) => checked((byte)CodedIndex.TypeDefOrRef(type));
MemberReferenceHandle Member(TypeReferenceHandle type, string name, params byte[] sig) =>
    md.AddMemberReference(type, Name(name), md.GetOrAddBlob(sig));

var obj = TypeRef("Object");
var attribute = md.AddTypeReference(components, Name("System.ComponentModel"), Name("DefaultEventAttribute"));
var ctor = Member(attribute, ".ctor", 0x20, 1, 1, 0x0e);
var text = TypeRef("String");
var substring = Member(text, "Substring", 0x20, 1, 0x0e, 8);
var hash = Member(text, "GetHashCode", 0x20, 1, 8, 0x11, Ref(TypeRef("StringComparison")));
var fields = MetadataTokens.FieldDefinitionHandle(1);
var methods = MetadataTokens.MethodDefinitionHandle(1);
md.AddTypeDefinition(0, default, Name("<Module>"), default, fields, methods);
md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
    default, Name(owner), obj, fields, methods);
var entries = new List<(string Name, int Offset, int Token, string Type, string Method)>();

// C# normally encodes the virtual slot declared on Object.
foreach (bool equals in new[] { true, false })
{
    var il = new InstructionEncoder(new BlobBuilder());
    void Emit(ILOpCode op, EntityHandle token) { il.OpCode(op); il.Token(token); }
    il.LoadString(md.GetOrAddUserString("Changed"));
    il.LoadArgument(0);
    il.LoadConstantI4(1);
    il.OpCode(ILOpCode.And);
    Emit(ILOpCode.Callvirt, substring);
    if (!equals)
    {
        // Compare the two salted hashes within each process.
        il.OpCode(ILOpCode.Dup);
        il.LoadConstantI4((int)StringComparison.Ordinal);
        Emit(ILOpCode.Callvirt, hash);
        il.StoreArgument(0);
    }
    Emit(ILOpCode.Newobj, ctor);
    if (equals)
    {
        il.LoadString(md.GetOrAddUserString("Changed"));
        Emit(ILOpCode.Newobj, ctor);
    }
    var entry = equals ? "DefaultEventEquals" : "DefaultEventHash";
    var operation = equals ? "Equals" : "GetHashCode";
    var target = equals ? Member(attribute, operation, 0x20, 1, 2, 0x1c)
                        : Member(attribute, operation, 0x20, 0, 8);
    entries.Add((entry, il.Offset, MetadataTokens.GetToken(target),
                 "System.ComponentModel.DefaultEventAttribute", operation));
    Emit(ILOpCode.Callvirt, target);
    if (!equals)
    {
        il.LoadArgument(0);
        il.OpCode(ILOpCode.Ceq);
    }
    il.OpCode(ILOpCode.Ret);
    md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
        Name(entry), md.GetOrAddBlob(new byte[] { 0, 1, 8, 8 }),
        bodies.AddMethodBody(il, 4), MetadataTokens.ParameterHandle(1));
}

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
