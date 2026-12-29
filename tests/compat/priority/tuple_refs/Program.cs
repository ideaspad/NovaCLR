using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

// C# normally emits Object virtual slots. Direct calls with closed parents
// let both VMs execute the exact Tuple and ValueTuple override declarations.
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
const string owner = "TupleRefs";
var md = new MetadataBuilder();
var code = new BlobBuilder();
var bodies = new MethodBodyStreamEncoder(code);
var id = new Guid("28c51f20-2712-4307-b84f-1fd96f91e775");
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
var objectHash = Member(objectType, "GetHashCode", 0x20, 0, 8);
md.AddTypeDefinition(0, default, Name("<Module>"), default, MetadataTokens.FieldDefinitionHandle(1),
    MetadataTokens.MethodDefinitionHandle(1));
md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
    default, Name(owner), objectType, MetadataTokens.FieldDefinitionHandle(1), MetadataTokens.MethodDefinitionHandle(1));
var entries = new List<(string Name, int Offset, int Token, string Type, string Method)>();

foreach (bool value in new[] { false, true })
{
    string prefix = value ? "ValueTuple" : "Tuple";
    byte[] tail = [];
    MemberReferenceHandle tailCtor = default;
    for (int n = value ? 0 : 1; n <= 8; ++n)
    {
        string typeName = n == 0 ? prefix : $"{prefix}`{n}";
        var type = TypeRef(typeName);
        var shape = new BlobBuilder();
        if (n != 0) shape.WriteByte(0x15);
        shape.WriteByte(value ? (byte)0x11 : (byte)0x12);
        shape.WriteCompressedInteger(CodedIndex.TypeDefOrRef(type));
        if (n != 0) shape.WriteByte((byte)n);
        for (int i = 0; i < n; ++i)
        {
            if (i == 7) shape.WriteBytes(tail);
            else shape.WriteByte(8);
        }
        EntityHandle parent = n == 0 ? type : md.AddTypeSpecification(md.GetOrAddBlob(shape));
        var locals = md.AddStandaloneSignature(md.GetOrAddBlob((byte[])[7, 1, .. shape.ToArray()]));
        MemberReferenceHandle ctor = default;
        if (n != 0)
        {
            var signature = new List<byte> { 0x20, (byte)n, 1 };
            for (byte i = 0; i < n; ++i) signature.AddRange([0x13, i]);
            ctor = Member(parent, ".ctor", signature.ToArray());
            if (n == 1) { tail = shape.ToArray(); tailCtor = ctor; }
        }

        foreach (string op in new[] { "Equals", "GetHashCode", "ToString" })
        {
            var il = new InstructionEncoder(new BlobBuilder());
            void NewTuple(bool constant)
            {
                if (n == 0) { il.LoadLocal(0); return; }
                for (int i = 0; i < n; ++i)
                {
                    if (constant) il.LoadConstantI4(i);
                    else { il.LoadArgument(0); il.LoadConstantI4(i); il.OpCode(ILOpCode.Xor); }
                    if (i == 7) { il.OpCode(ILOpCode.Newobj); il.Token(tailCtor); }
                }
                il.OpCode(ILOpCode.Newobj);
                il.Token(ctor);
            }
            if (n != 0) { NewTuple(false); il.StoreLocal(0); }
            if (value) il.LoadLocalAddress(0);
            else il.LoadLocal(0);
            if (op == "Equals")
            {
                NewTuple(true);
                if (value) { il.OpCode(ILOpCode.Box); il.Token(parent); }
            }
            var target = op switch
            {
                "Equals" => Member(parent, op, 0x20, 1, 2, 0x1c),
                "GetHashCode" => Member(parent, op, 0x20, 0, 8),
                _ => Member(parent, op, 0x20, 0, 0x0e)
            };
            string entry = $"{prefix}{n}{op}";
            entries.Add((entry, il.Offset, MetadataTokens.GetToken(target), "System." + typeName, op));
            il.Call(target);
            if (op == "ToString")
            {
                il.OpCode(ILOpCode.Callvirt);
                il.Token(stringLength);
            }
            if (op == "GetHashCode" && value && n > 1)
            {
                // HashCode.Combine is salted by the process. Compare a direct
                // call with a second call through the constrained Object slot.
                il.LoadLocalAddress(0);
                il.OpCode(ILOpCode.Constrained);
                il.Token(parent);
                il.OpCode(ILOpCode.Callvirt);
                il.Token(objectHash);
                il.OpCode(ILOpCode.Ceq);
            }
            il.OpCode(ILOpCode.Ret);
            md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
                Name(entry), md.GetOrAddBlob(new byte[] { 0, 1, 8, 8 }),
                bodies.AddMethodBody(il, 12, locals, MethodBodyAttributes.InitLocals), MetadataTokens.ParameterHandle(1));
        }
    }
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
    var definition = declaring.IsGenericType ? declaring.GetGenericTypeDefinition() : declaring;
    if (il[entry.Offset] != 0x28 || token != entry.Token || token >> 24 != 10 ||
        definition.FullName != entry.Type || target.Name != entry.Method || !target.IsPublic ||
        !target.IsVirtual || target.IsStatic || !declared.Add((definition, entry.Method)))
        throw new InvalidDataException(entry.Name);
    var call = method.CreateDelegate<Func<int, int>>();
    var values = new[] { 0, 1, -1, int.MinValue, int.MaxValue }.Select(call);
    rows.WriteLine($"{owner}\t{entry.Name}\t{string.Join("\t", values)}");
    sites.WriteLine($"{owner}::{entry.Name}\tIL_{entry.Offset:X4}\t28\t{token:X8}\t" +
                    $"{owner}::{entry.Name}\t{method.MetadataToken:X8}");
}
Console.WriteLine($"{Environment.Version} {declared.Count}");
