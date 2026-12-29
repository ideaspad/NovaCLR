using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

// C# normally emits Object virtual slots. Direct calls with closed parents
// let both VMs execute the exact span and memory override declarations.
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
CultureInfo.CurrentUICulture = CultureInfo.InvariantCulture;
const string owner = "MemoryRefs";
var md = new MetadataBuilder();
var code = new BlobBuilder();
var bodies = new MethodBodyStreamEncoder(code);
var id = new Guid("05ac6e1a-2712-4307-b84f-1fd96f91e775");
StringHandle Name(string s) => md.GetOrAddString(s);
md.AddModule(0, Name(owner + ".dll"), md.GetOrAddGuid(id), default, default);
md.AddAssembly(Name(owner), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
var runtime = md.AddAssemblyReference(Name("System.Runtime"), new Version(10, 0, 0, 0), default,
    md.GetOrAddBlob(Convert.FromHexString("B03F5F7F11D50A3A")), 0, default);
TypeReferenceHandle TypeRef(string name) => md.AddTypeReference(runtime, Name("System"), Name(name));
MemberReferenceHandle Member(EntityHandle parent, string name, params byte[] signature) =>
    md.AddMemberReference(parent, Name(name), md.GetOrAddBlob(signature));
var objectType = TypeRef("Object");
var int32 = TypeRef("Int32");
var stringType = TypeRef("String");
var stringLength = Member(stringType, "get_Length", 0x20, 0, 8);
var stringChar = Member(stringType, "get_Chars", 0x20, 1, 3, 8);
var objectHash = Member(objectType, "GetHashCode", 0x20, 0, 8);
md.AddTypeDefinition(0, default, Name("<Module>"), default, MetadataTokens.FieldDefinitionHandle(1),
    MetadataTokens.MethodDefinitionHandle(1));
md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
    default, Name(owner), objectType, MetadataTokens.FieldDefinitionHandle(1), MetadataTokens.MethodDefinitionHandle(1));
var entries = new List<(string Name, int Offset, int Token, string Type, string Method)>();

var notSupported = TypeRef("NotSupportedException");
var message = Member(TypeRef("Exception"), "get_Message", 0x20, 0, 0x0e);
var sameText = Member(stringType, "Equals", 0x20, 1, 2, 0x0e);
foreach (string prefix in new[] { "Memory", "ReadOnlyMemory", "Span", "ReadOnlySpan" })
{
    string typeName = prefix + "`1";
    var type = TypeRef(typeName);
    var shape = new BlobBuilder();
    shape.WriteByte(0x15);
    shape.WriteByte(0x11);
    shape.WriteCompressedInteger(CodedIndex.TypeDefOrRef(type));
    shape.WriteByte(1);
    shape.WriteByte(8);
    EntityHandle parent = md.AddTypeSpecification(md.GetOrAddBlob(shape));
    var locals = md.AddStandaloneSignature(md.GetOrAddBlob((byte[])[7, 2, .. shape.ToArray(), 8]));
    var ctor = Member(parent, ".ctor", 0x20, 1, 1, 0x1d, 0x13, 0);
    foreach (string op in new[] { "Equals", "GetHashCode", "ToString" })
    {
        var flow = new ControlFlowBuilder();
        var il = new InstructionEncoder(new BlobBuilder(), flow);
        bool throws = prefix.EndsWith("Span", StringComparison.Ordinal) && op != "ToString";
        var begin = il.DefineLabel();
        var handler = il.DefineLabel();
        var success = il.DefineLabel();
        var caught = il.DefineLabel();

        // Vary the backing array length across zero, single and multiple digits.
        il.LoadArgument(0);
        il.LoadConstantI4(255);
        il.OpCode(ILOpCode.And);
        il.LoadArgument(0);
        il.LoadConstantI4(29);
        il.OpCode(ILOpCode.Shr_un);
        il.OpCode(ILOpCode.Add);
        il.OpCode(ILOpCode.Newarr);
        il.Token(int32);
        il.OpCode(ILOpCode.Newobj);
        il.Token(ctor);
        il.StoreLocal(0);

        il.MarkLabel(begin);
        il.LoadLocalAddress(0);
        if (op == "Equals") il.OpCode(ILOpCode.Ldnull);
        var target = op switch
        {
            "Equals" => Member(parent, op, 0x20, 1, 2, 0x1c),
            "GetHashCode" => Member(parent, op, 0x20, 0, 8),
            _ => Member(parent, op, 0x20, 0, 0x0e)
        };
        string entry = $"{prefix}{op}";
        entries.Add((entry, il.Offset, MetadataTokens.GetToken(target), "System." + typeName, op));
        il.Call(target);
        if (op == "ToString")
        {
            // Combine total length with the last digit in "<Int32>[length]".
            il.OpCode(ILOpCode.Dup);
            il.OpCode(ILOpCode.Callvirt);
            il.Token(stringLength);
            il.OpCode(ILOpCode.Dup);
            il.StoreLocal(1);
            il.LoadConstantI4(2);
            il.OpCode(ILOpCode.Sub);
            il.OpCode(ILOpCode.Callvirt);
            il.Token(stringChar);
            il.LoadConstantI4(8);
            il.OpCode(ILOpCode.Shl);
            il.LoadLocal(1);
            il.OpCode(ILOpCode.Or);
        }
        else if (throws)
        {
            // Only NotSupportedException is the expected public contract.
            // The call must execute in both VMs and be traced even when it throws.
            il.OpCode(ILOpCode.Pop);
            il.Branch(ILOpCode.Leave, success);
            il.MarkLabel(handler);
            il.OpCode(ILOpCode.Callvirt);
            il.Token(message);
            il.LoadString(md.GetOrAddUserString(op == "Equals"
                ? "Equals() on Span and ReadOnlySpan is not supported. Use operator== instead."
                : "GetHashCode() on Span and ReadOnlySpan is not supported."));
            il.OpCode(ILOpCode.Callvirt);
            il.Token(sameText);
            il.StoreLocal(1);
            il.Branch(ILOpCode.Leave, caught);
            il.MarkLabel(success);
            il.LoadConstantI4(0);
            il.OpCode(ILOpCode.Ret);
            il.MarkLabel(caught);
            il.LoadLocal(1);
            flow.AddCatchRegion(begin, handler, handler, success, notSupported);
        }
        else if (op == "GetHashCode")
        {
            // Array identity hashes are runtime local. Compare to a second
            // call on the same view through the constrained Object slot.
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
    var values = new[] { 0, 1, -1, int.MinValue, int.MaxValue }.Select(call).ToArray();
    if (entry.Type.Contains("Span", StringComparison.Ordinal) && entry.Method != "ToString" &&
        values.Any(value => value != 1))
        throw new InvalidDataException("unexpected exception or message for " + entry.Name);
    rows.WriteLine($"{owner}\t{entry.Name}\t{string.Join("\t", values)}");
    sites.WriteLine($"{owner}::{entry.Name}\tIL_{entry.Offset:X4}\t28\t{token:X8}\t" +
                    $"{owner}::{entry.Name}\t{method.MetadataToken:X8}");
}
Console.WriteLine($"{Environment.Version} {declared.Count}");

