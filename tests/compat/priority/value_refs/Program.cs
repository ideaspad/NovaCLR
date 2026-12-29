using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
const string owner = "ValueRefs";
var md = new MetadataBuilder();
var code = new BlobBuilder();
var bodies = new MethodBodyStreamEncoder(code);
var id = new Guid("ffab4944-6f90-4ec7-89b3-ea7919369c11");
StringHandle Name(string s) => md.GetOrAddString(s);
md.AddModule(0, Name(owner + ".dll"), md.GetOrAddGuid(id), default, default);
md.AddAssembly(Name(owner), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
var runtime = md.AddAssemblyReference(Name("System.Runtime"), new Version(10, 0, 0, 0), default,
    md.GetOrAddBlob(Convert.FromHexString("B03F5F7F11D50A3A")), 0, default);
TypeReferenceHandle TypeRef(string name) => md.AddTypeReference(runtime, Name("System"), Name(name));
MemberReferenceHandle Member(EntityHandle parent, string name, params byte[] signature) =>
    md.AddMemberReference(parent, Name(name), md.GetOrAddBlob(signature));
var objectType = TypeRef("Object");
var stringLength = Member(TypeRef("String"), "get_Length", 0x20, 0, 8);
var intType = TypeRef("Int32");
var enumType = TypeRef("Enum");
var indexType = TypeRef("Index");
var rangeType = TypeRef("Range");
var nullable = TypeRef("Nullable`1");
var segment = TypeRef("ArraySegment`1");
var firstMethod = MetadataTokens.MethodDefinitionHandle(1);
var firstField = MetadataTokens.FieldDefinitionHandle(1);
md.AddTypeDefinition(0, default, Name("<Module>"), default, firstField, firstMethod);
var sample = md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Sealed,
    default, Name("Code"), enumType, firstField, firstMethod);
md.AddFieldDefinition(FieldAttributes.Public | FieldAttributes.SpecialName | FieldAttributes.RTSpecialName,
    Name("value__"), md.GetOrAddBlob(new byte[] { 6, 8 }));
md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
    default, Name(owner), objectType, MetadataTokens.FieldDefinitionHandle(2), firstMethod);

// The fixed table contains fewer than 32 TypeRefs. Every coded index fits in one byte.
byte Enc(TypeReferenceHandle type) => checked((byte)CodedIndex.TypeDefOrRef(type));
byte[] Closed(TypeReferenceHandle type) => [0x15, 0x11, Enc(type), 1, 8];
var optional = md.AddTypeSpecification(md.GetOrAddBlob(Closed(nullable)));
var view = md.AddTypeSpecification(md.GetOrAddBlob(Closed(segment)));
var optionalCtor = Member(optional, ".ctor", 0x20, 1, 1, 0x13, 0);
var getValue = Member(optional, "GetValueOrDefault", 0x20, 0, 0x13, 0);
var indexCtor = Member(indexType, ".ctor", 0x20, 2, 1, 8, 2);
var rangeCtor = Member(rangeType, ".ctor", 0x20, 2, 1, 0x11, Enc(indexType), 0x11, Enc(indexType));
var entries = new List<(string Name, int Offset, int Token, string Type, string Method)>();

void Define(string family, string op)
{
    var il = new InstructionEncoder(new BlobBuilder());
    var parent = family switch
    {
        "Nullable" => (EntityHandle)optional, "Enum" => enumType,
        "ArraySegment" => view, "Index" => indexType, "Range" => rangeType,
        _ => throw new ArgumentOutOfRangeException(nameof(family))
    };
    byte[] sig = op switch
    {
        "Equals" => [0x20, 1, 2, 0x1c],
        "GetHashCode" => [0x20, 0, 8],
        "ToString" => [0x20, 0, 0x0e],
        "op_Implicit" => [0, 1, 0x15, 0x11, Enc(nullable), 1, 0x13, 0, 0x13, 0],
        "op_Explicit" => [0, 1, 0x13, 0, 0x15, 0x11, Enc(nullable), 1, 0x13, 0],
        _ => throw new ArgumentOutOfRangeException(nameof(op))
    };
    var target = Member(parent, op, sig);
    var locals = default(StandaloneSignatureHandle);
    void Local(byte[] shape) => locals = md.AddStandaloneSignature(md.GetOrAddBlob((byte[])[7, 1, .. shape]));
    void New(MemberReferenceHandle ctor) { il.OpCode(ILOpCode.Newobj); il.Token(ctor); }
    void Box(EntityHandle type) { il.OpCode(ILOpCode.Box); il.Token(type); }
    void Index(bool end)
    {
        il.LoadArgument(0);
        il.LoadConstantI4(int.MaxValue);
        il.OpCode(ILOpCode.And);
        il.LoadConstantI4(end ? 1 : 0);
        New(indexCtor);
    }
    switch (family)
    {
        case "Nullable":
            Local(Closed(nullable));
            il.LoadArgument(0);
            if (op == "op_Implicit") break;
            New(optionalCtor);
            if (op == "op_Explicit") break;
            il.StoreLocal(0);
            il.LoadLocalAddress(0);
            if (op == "Equals") { il.LoadConstantI4(0); Box(intType); }
            break;
        case "Enum":
            il.LoadArgument(0);
            Box(sample);
            if (op == "Equals") { il.LoadConstantI4(0); Box(sample); }
            break;
        case "Index":
            Local([0x11, Enc(indexType)]);
            Index(true);
            il.StoreLocal(0);
            il.LoadLocalAddress(0);
            if (op == "Equals") { il.LoadLocal(0); Box(indexType); }
            break;
        case "Range":
            Local([0x11, Enc(rangeType)]);
            Index(false);
            Index(true);
            New(rangeCtor);
            il.StoreLocal(0);
            il.LoadLocalAddress(0);
            if (op == "Equals") { il.LoadLocal(0); Box(rangeType); }
            break;
        case "ArraySegment":
            // default(ArraySegment<int>) has no backing array and a zero hash.
            Local(Closed(segment));
            il.LoadLocalAddress(0);
            if (op == "Equals") { il.LoadArgument(0); Box(intType); }
            break;
    }
    string entry = family + op;
    string typeName = "System." + family + (family is "Nullable" or "ArraySegment" ? "`1" : "");
    entries.Add((entry, il.Offset, MetadataTokens.GetToken(target), typeName, op));
    il.Call(target);
    if (family == "Range" && op == "GetHashCode")
    {
        // Compare in-process stability. The second call is support, not a new declaration.
        il.LoadLocalAddress(0);
        il.Call(Member(rangeType, op, sig));
        il.OpCode(ILOpCode.Ceq);
    }
    if (op == "ToString") { il.OpCode(ILOpCode.Callvirt); il.Token(stringLength); }
    if (op == "op_Implicit")
    {
        il.StoreLocal(0);
        il.LoadLocalAddress(0);
        il.Call(getValue);
    }
    il.OpCode(ILOpCode.Ret);
    md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
        Name(entry), md.GetOrAddBlob(new byte[] { 0, 1, 8, 8 }),
        bodies.AddMethodBody(il, 4, locals, MethodBodyAttributes.InitLocals), MetadataTokens.ParameterHandle(1));
}
foreach (var op in new[] { "Equals", "GetHashCode", "ToString", "op_Implicit", "op_Explicit" }) Define("Nullable", op);
foreach (var op in new[] { "Equals", "GetHashCode", "ToString" }) Define("Enum", op);
foreach (var op in new[] { "GetHashCode", "ToString" }) Define("Index", op);
Define("Range", "ToString");
foreach (var op in new[] { "Equals", "GetHashCode" }) Define("ArraySegment", op);

Define("Index", "Equals");
Define("Range", "Equals");
Define("Range", "GetHashCode");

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
    var definition = declaring.IsGenericType ? declaring.GetGenericTypeDefinition() : declaring;
    if (il[entry.Offset] != 0x28 || token != entry.Token || token >> 24 != 10 ||
        definition.FullName != entry.Type || target.Name != entry.Method || !target.IsPublic ||
        target.IsStatic != entry.Method.StartsWith("op_", StringComparison.Ordinal) || !declared.Add((definition, entry.Method)))
        throw new InvalidDataException(entry.Name);
    var call = method.CreateDelegate<Func<int, int>>();
    var values = new[] { 0, 1, -1, int.MinValue, int.MaxValue }.Select(call);
    rows.WriteLine($"{owner}\t{entry.Name}\t{string.Join("\t", values)}");
    sites.WriteLine($"{owner}::{entry.Name}\tIL_{entry.Offset:X4}\t28\t{token:X8}\t" +
                    $"{owner}::{entry.Name}\t{method.MetadataToken:X8}");
}
Console.WriteLine($"{Environment.Version} {declared.Count}");
