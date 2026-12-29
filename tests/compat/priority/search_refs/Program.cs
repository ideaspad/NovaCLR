using System.Buffers;
using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

// C# 14 can select a ReadOnlySpan<char> overload for a writable span.
// Name both writable overloads in MemberRefs so no overload resolution occurs.
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
const string owner = "SearchRefs";
var md = new MetadataBuilder();
var code = new BlobBuilder();
var bodies = new MethodBodyStreamEncoder(code);
var id = new Guid("35ab3a7d-305d-4e9f-bcc1-eaac1b9e23f5");
StringHandle Name(string name) => md.GetOrAddString(name);
md.AddModule(0, Name(owner + ".dll"), md.GetOrAddGuid(id), default, default);
md.AddAssembly(Name(owner), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
AssemblyReferenceHandle Framework(string name, string key) => md.AddAssemblyReference(Name(name),
    new Version(10, 0, 0, 0), default, md.GetOrAddBlob(Convert.FromHexString(key)), 0, default);
var runtime = Framework("System.Runtime", "B03F5F7F11D50A3A");
var memory = Framework("System.Memory", "CC7B13FFCD2DDD51");
TypeReferenceHandle Runtime(string name, string ns = "System") => md.AddTypeReference(runtime, Name(ns), Name(name));
var obj = Runtime("Object");
var text = Runtime("String");
var span = Runtime("Span`1");
var readOnly = Runtime("ReadOnlySpan`1");
var values = Runtime("SearchValues`1", "System.Buffers");
var factory = Runtime("SearchValues", "System.Buffers");
var comparison = Runtime("StringComparison");
var extensions = md.AddTypeReference(memory, Name("System"), Name("MemoryExtensions"));
var firstField = MetadataTokens.FieldDefinitionHandle(1);
var firstMethod = MetadataTokens.MethodDefinitionHandle(1);
md.AddTypeDefinition(0, default, Name("<Module>"), default, firstField, firstMethod);
md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
    default, Name(owner), obj, firstField, firstMethod);

byte Enc(TypeReferenceHandle type)
{
    int value = CodedIndex.TypeDefOrRef(type);
    return value < 128 ? (byte)value : throw new InvalidDataException("TypeRef compression");
}
MemberReferenceHandle Ref(EntityHandle parent, string name, params byte[] sig) =>
    md.AddMemberReference(parent, Name(name), md.GetOrAddBlob(sig));
byte[] chars = [0x15, 0x11, Enc(span), 1, 3];
byte[] strings = [0x15, 0x11, Enc(readOnly), 1, 0x0e];
byte[] search = [0x15, 0x12, Enc(values), 1, 0x0e];
var contains = Ref(extensions, "ContainsAny", [0, 2, 2, .. chars, .. search]);
var index = Ref(extensions, "IndexOfAny", [0, 2, 8, .. chars, .. search]);
var toChars = Ref(text, "ToCharArray", 0x20, 0, 0x1d, 3);
var slice = Ref(md.AddTypeSpecification(md.GetOrAddBlob(chars)), ".ctor", 0x20, 3, 1, 0x1d, 0x13, 0, 8, 8);
var terms = Ref(md.AddTypeSpecification(md.GetOrAddBlob(strings)), ".ctor", 0x20, 1, 1, 0x1d, 0x13, 0);
var create = Ref(factory, "Create", [0, 2, .. search, .. strings, 0x11, Enc(comparison)]);
var locals = md.AddStandaloneSignature(md.GetOrAddBlob(new byte[] { 7, 1, 8 }));
var entries = new List<(string Name, int Offset, int Token, Type Result)>();
foreach (var (name, target, result) in new[]
{
    ("ContainsAny", contains, typeof(bool)),
    ("IndexOfAny", index, typeof(int))
})
{
    var il = new InstructionEncoder(new BlobBuilder());
    void Emit(ILOpCode op, EntityHandle token) { il.OpCode(op); il.Token(token); }
    // Starts 0, 1, 9, 4 and 5 yield two matches at slice start, one later
    // match, an empty slice and a non-empty miss. The trailing "cd" lies
    // outside every slice, even though it is present in the backing array.
    il.LoadArgument(0);
    il.LoadConstantI4(3);
    il.OpCode(ILOpCode.And);
    il.LoadArgument(0);
    il.LoadConstantI4(30);
    il.OpCode(ILOpCode.Shr_un);
    il.LoadConstantI4(1);
    il.OpCode(ILOpCode.Shl);
    il.OpCode(ILOpCode.Add);
    il.StoreLocal(0);
    il.LoadString(md.GetOrAddUserString("xABxCDxxxcd"));
    Emit(ILOpCode.Callvirt, toChars);
    il.LoadLocal(0);
    il.LoadConstantI4(9);
    il.LoadLocal(0);
    il.OpCode(ILOpCode.Sub);
    Emit(ILOpCode.Newobj, slice);

    // Put the later match first. IndexOfAny must return the earliest match.
    il.LoadConstantI4(2);
    Emit(ILOpCode.Newarr, text);
    foreach (var (position, term) in new[] { (0, "cd"), (1, "ab") })
    {
        il.OpCode(ILOpCode.Dup);
        il.LoadConstantI4(position);
        il.LoadString(md.GetOrAddUserString(term));
        il.OpCode(ILOpCode.Stelem_ref);
    }
    Emit(ILOpCode.Newobj, terms);
    il.LoadConstantI4((int)StringComparison.OrdinalIgnoreCase);
    il.Call(create);
    entries.Add((name, il.Offset, MetadataTokens.GetToken(target), result));
    il.Call(target);
    il.OpCode(ILOpCode.Ret);
    md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
        Name(name), md.GetOrAddBlob(new byte[] { 0, 1, 8, 8 }),
        bodies.AddMethodBody(il, 5, locals, MethodBodyAttributes.InitLocals), MetadataTokens.ParameterHandle(1));
}

var pe = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(md),
    code, deterministicIdProvider: _ => new BlobContentId(id, 0));
var output = new BlobBuilder();
pe.Serialize(output);
byte[] image = output.ToArray();
File.WriteAllBytes(owner + ".dll", image);
using var reader = new PEReader(new MemoryStream(image));
var metadata = reader.GetMetadataReader();
var fixture = Assembly.Load(image).GetType(owner, true)!;
using var rows = new StreamWriter("cases.tsv");
using var sites = new StreamWriter("sites.tsv");
Type[] parameters = [typeof(Span<char>), typeof(SearchValues<string>)];
foreach (var entry in entries)
{
    var method = fixture.GetMethod(entry.Name)!;
    var body = method.GetMethodBody()!.GetILAsByteArray()!;
    int token = BinaryPrimitives.ReadInt32LittleEndian(body.AsSpan(entry.Offset + 1));
    var actual = (MethodInfo)method.Module.ResolveMethod(token)!;
    var member = metadata.GetMemberReference((MemberReferenceHandle)MetadataTokens.Handle(token));
    if (body[entry.Offset] != 0x28 || token != entry.Token || member.Parent != extensions ||
        actual.DeclaringType != typeof(MemoryExtensions) || actual.Name != entry.Name ||
        !actual.IsPublic || !actual.IsStatic || actual.IsGenericMethod || actual.ReturnType != entry.Result ||
        !actual.GetParameters().Select(p => p.ParameterType).SequenceEqual(parameters))
        throw new InvalidDataException("Wrong writable overload for " + entry.Name);
    var call = method.CreateDelegate<Func<int, int>>();
    var results = new[] { 0, 1, -1, int.MinValue, int.MaxValue }.Select(call);
    rows.WriteLine($"{owner}\t{entry.Name}\t{string.Join("\t", results)}");
    sites.WriteLine($"{owner}::{entry.Name}\tIL_{entry.Offset:X4}\t28\t{token:X8}\t" +
                    $"{owner}::{entry.Name}\t{method.MetadataToken:X8}");
}
Console.WriteLine($"{Environment.Version} {entries.Count}");

