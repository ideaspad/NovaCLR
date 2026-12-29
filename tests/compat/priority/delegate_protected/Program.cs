using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
const string owner = "DelegateAccess";
const string serialization = "System.Runtime.Serialization";
var md = new MetadataBuilder();
var code = new BlobBuilder();
var bodies = new MethodBodyStreamEncoder(code);
var id = new Guid("227f33b1-291d-4479-bdb5-04dda57d07ef");
StringHandle Name(string text) => md.GetOrAddString(text);
md.AddModule(0, Name(owner + ".dll"), md.GetOrAddGuid(id), default, default);
md.AddAssembly(Name(owner), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
var runtime = md.AddAssemblyReference(Name("System.Runtime"), new Version(10, 0, 0, 0), default,
    md.GetOrAddBlob(Convert.FromHexString("B03F5F7F11D50A3A")), 0, default);
TypeReferenceHandle TypeRef(string name, string ns = "System") =>
    md.AddTypeReference(runtime, Name(ns), Name(name));
byte Ref(TypeReferenceHandle h) => checked((byte)CodedIndex.TypeDefOrRef(h));
MemberReferenceHandle Member(TypeReferenceHandle type, string name, params byte[] signature) =>
    md.AddMemberReference(type, Name(name), md.GetOrAddBlob(signature));
var obj = TypeRef("Object");
var type = TypeRef("Type");
var methodInfo = TypeRef("MethodInfo", "System.Reflection");
var action = Member(TypeRef("Action"), ".ctor", 0x20, 2, 1, 0x1c, 0x18);
var single = TypeRef("Delegate");
var multi = TypeRef("MulticastDelegate");
var info = TypeRef("SerializationInfo", serialization);
var context = TypeRef("StreamingContext", serialization);
var serializationException = TypeRef("SerializationException", serialization);
var locals = md.AddStandaloneSignature(md.GetOrAddBlob(new byte[] { 7, 2, 0x11, Ref(context), 8 }));
var fields = MetadataTokens.FieldDefinitionHandle(1);
var methods = MetadataTokens.MethodDefinitionHandle(1);
md.AddTypeDefinition(0, default, Name("<Module>"), default, fields, methods);
md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
    default, Name(owner), obj, fields, methods);
var noop = new InstructionEncoder(new BlobBuilder());
noop.OpCode(ILOpCode.Ret);
var target = md.AddMethodDefinition(MethodAttributes.Assembly | MethodAttributes.Static, MethodImplAttributes.IL,
    Name("Noop"), md.GetOrAddBlob(new byte[] { 0, 0, 1 }), bodies.AddMethodBody(noop), MetadataTokens.ParameterHandle(1));
var cases = new List<(string Entry, string Parent, string Name, int Site, int Token)>();

// The caller is an unrelated type. Family access is checked by the JIT and
// failures must never be credited as successful protected API invocations.
void Add(bool multicast, string member, string suffix, params byte[] signature)
{
    string parent = multicast ? "MulticastDelegate" : "Delegate";
    string entry = parent + suffix;
    var reference = Member(multicast ? multi : single, member, signature);
    var flow = new ControlFlowBuilder();
    var il = new InstructionEncoder(new BlobBuilder(), flow);
    var begin = il.DefineLabel();
    var handler = il.DefineLabel();
    var done = il.DefineLabel();
    bool serialize = member == "GetObjectData";
    bool constructor = member == ".ctor";
    void Emit(ILOpCode op, EntityHandle token) { il.OpCode(op); il.Token(token); }
    if (serialize) il.MarkLabel(begin);
    il.OpCode(ILOpCode.Ldnull);
    if (constructor)
        il.LoadString(md.GetOrAddUserString("Noop"));
    else
    {
        Emit(ILOpCode.Ldftn, target);
        Emit(ILOpCode.Newobj, action);
        if (member != "GetMethodImpl") il.OpCode(ILOpCode.Ldnull);
        if (serialize) il.LoadLocal(0);
    }
    cases.Add((entry, parent, member, il.Offset, MetadataTokens.GetToken(reference)));
    Emit(constructor ? ILOpCode.Newobj : ILOpCode.Callvirt, reference);
    if (serialize)
    {
        il.Branch(ILOpCode.Leave, done);
        il.MarkLabel(handler);
        il.OpCode(ILOpCode.Pop);
        il.LoadArgument(0);
        il.LoadConstantI4(73);
        il.OpCode(ILOpCode.Xor);
        il.StoreLocal(1);
        il.Branch(ILOpCode.Leave, done);
        il.MarkLabel(done);
        il.LoadLocal(1);
        flow.AddCatchRegion(begin, handler, handler, done, serializationException);
    }
    else
    {
        il.OpCode(ILOpCode.Pop);
        il.LoadArgument(0);
    }
    il.OpCode(ILOpCode.Ret);
    md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL, Name(entry),
        md.GetOrAddBlob(new byte[] { 0, 1, 8, 8 }),
        bodies.AddMethodBody(il, 4, serialize ? locals : default, MethodBodyAttributes.InitLocals),
        MetadataTokens.ParameterHandle(1));
}

foreach (var m in new[] { false, true })
{
    Add(m, "GetObjectData", "Serialize", 0x20, 2, 1, 0x12, Ref(info), 0x11, Ref(context));
    Add(m, ".ctor", "ObjectCtor", 0x20, 2, 1, 0x1c, 0x0e);
    Add(m, ".ctor", "TypeCtor", 0x20, 2, 1, 0x12, Ref(type), 0x0e);
    foreach (string name in new[] { "CombineImpl", "RemoveImpl" })
        Add(m, name, name, 0x20, 1, 0x12, Ref(single), 0x12, Ref(single));
    Add(m, "GetMethodImpl", "Method", 0x20, 0, 0x12, Ref(methodInfo));
}
Add(false, "DynamicInvokeImpl", "Dynamic", 0x20, 1, 0x1c, 0x1d, 0x1c);

// The same MemberRefs are reached through unrelated and authorized callers.
var methodAccess = TypeRef("MethodAccessException");
var invalidOperation = TypeRef("InvalidOperationException");
var integer = TypeRef("Int32");
var handle = TypeRef("RuntimeTypeHandle");
var getType = Member(type, "GetTypeFromHandle", 0, 1, 0x12, Ref(type), 0x11, Ref(handle));
var list = Member(single, "GetInvocationList", 0x20, 0, 0x1d, 0x12, Ref(single));
var objectCtor = Member(obj, ".ctor", 0x20, 0, 1);
var sig = md.GetOrAddBlob(new byte[] { 0, 1, 8, 8 });
var first = MetadataTokens.ParameterHandle(1);
MethodDefinitionHandle Next() => MetadataTokens.MethodDefinitionHandle(md.GetRowCount(TableIndex.MethodDef) + 1);
const MethodAttributes pub = MethodAttributes.Public | MethodAttributes.Static;
var family = cases.Where(c => c.Name != "GetObjectData").ToArray();
var allowed = new List<(string Wrapper, int Offset, int Method)>();
var deniedMethods = new List<MethodDefinitionHandle>();
foreach (var item in family)
{
    var flow = new ControlFlowBuilder();
    var il = new InstructionEncoder(new BlobBuilder(), flow);
    var begin = il.DefineLabel();
    var handler = il.DefineLabel();
    var done = il.DefineLabel();
    il.MarkLabel(begin);
    il.LoadArgument(0);
    il.Call(MetadataTokens.MethodDefinitionHandle(2 + cases.IndexOf(item)));
    il.OpCode(ILOpCode.Pop);
    il.Branch(ILOpCode.Leave, done);
    il.MarkLabel(handler);
    il.OpCode(ILOpCode.Pop);
    il.LoadConstantI4(1);
    il.StoreLocal(1);
    il.Branch(ILOpCode.Leave, done);
    il.MarkLabel(done);
    il.LoadLocal(1);
    il.OpCode(ILOpCode.Ret);
    flow.AddCatchRegion(begin, handler, handler, done, item.Name == ".ctor" ? invalidOperation : methodAccess);
    deniedMethods.Add(md.AddMethodDefinition(pub, MethodImplAttributes.IL, Name("Reject" + item.Entry), sig,
        bodies.AddMethodBody(il, 2, locals, MethodBodyAttributes.InitLocals), first));
}
MethodDefinitionHandle Constant(string name, bool instance, int value)
{
    var il = new InstructionEncoder(new BlobBuilder());
    il.LoadConstantI4(value);
    il.OpCode(ILOpCode.Ret);
    const MethodAttributes localStatic = MethodAttributes.Assembly | MethodAttributes.Static;
    return md.AddMethodDefinition(instance ? MethodAttributes.Public : localStatic, MethodImplAttributes.IL, Name(name),
        md.GetOrAddBlob(new byte[] { instance ? (byte)0x20 : (byte)0, 0, 8 }), bodies.AddMethodBody(il), first);
}
var initial = Constant("Initial", false, 17);
Constant("Rebound", false, 41);
// The mixed probe, Target .ctor + Bind and Callback .ctor + Invoke precede Nested's methods.
int firstNested = MetadataTokens.GetRowNumber(Next()) + family.Length + 5;
var permittedMethods = new List<MethodDefinitionHandle>();
for (int i = 0; i < family.Length; ++i)
{
    var il = new InstructionEncoder(new BlobBuilder());
    il.LoadArgument(0);
    il.Call(MetadataTokens.MethodDefinitionHandle(firstNested + i));
    il.OpCode(ILOpCode.Ret);
    permittedMethods.Add(md.AddMethodDefinition(pub, MethodImplAttributes.IL, Name("Allow" + family[i].Entry), sig,
        bodies.AddMethodBody(il), first));
}
// One compiled entry reaches each MemberRef from two different callers.
// Alternating the order detects reuse of either an allow or a deny result.
var mixed = new InstructionEncoder(new BlobBuilder());
mixed.LoadArgument(0);
for (int i = 0; i < family.Length; ++i)
{
    mixed.Call(i % 2 == 0 ? deniedMethods[i] : permittedMethods[i]);
    mixed.LoadArgument(0);
    mixed.Call(i % 2 == 0 ? permittedMethods[i] : deniedMethods[i]);
    mixed.OpCode(ILOpCode.Add);
}
mixed.OpCode(ILOpCode.Ret);
md.AddMethodDefinition(pub, MethodImplAttributes.IL, Name("Mixed"), sig, bodies.AddMethodBody(mixed), first);
md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Sealed, default, Name("Target"), obj, fields, Next());
var init = new InstructionEncoder(new BlobBuilder());
init.LoadArgument(0);
init.Call(objectCtor);
init.OpCode(ILOpCode.Ret);
const MethodAttributes ctorFlags = MethodAttributes.Public | MethodAttributes.HideBySig |
    MethodAttributes.RTSpecialName | MethodAttributes.SpecialName;
var instanceCtor = md.AddMethodDefinition(ctorFlags, MethodImplAttributes.IL, Name(".ctor"),
    md.GetOrAddBlob(new byte[] { 0x20, 0, 1 }), bodies.AddMethodBody(init), first);
Constant("Bind", true, 29);
var callback = md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Sealed, default,
    Name("Callback"), multi, fields, Next());
var localCtor = md.AddMethodDefinition(ctorFlags, MethodImplAttributes.Runtime, Name(".ctor"),
    md.GetOrAddBlob(new byte[] { 0x20, 2, 1, 0x1c, 0x18 }), -1, first);
var invoke = md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.HideBySig |
    MethodAttributes.Virtual | MethodAttributes.NewSlot, MethodImplAttributes.Runtime, Name("Invoke"),
    md.GetOrAddBlob(new byte[] { 0x20, 0, 8 }), -1, first);
var nested = md.AddTypeDefinition(TypeAttributes.NestedPublic | TypeAttributes.Abstract | TypeAttributes.Sealed,
    default, Name("Nested"), obj, fields, Next());
md.AddNestedType(nested, callback);
foreach (var item in family)
{
    var il = new InstructionEncoder(new BlobBuilder());
    void Emit(ILOpCode op, EntityHandle token) { il.OpCode(op); il.Token(token); }
    il.OpCode(ILOpCode.Ldnull);
    Emit(ILOpCode.Ldftn, initial);
    Emit(ILOpCode.Newobj, localCtor);
    if (item.Name == ".ctor")
    {
        il.OpCode(ILOpCode.Dup);
        if (item.Entry.EndsWith("TypeCtor", StringComparison.Ordinal))
        {
            Emit(ILOpCode.Ldtoken, MetadataTokens.TypeDefinitionHandle(2));
            il.Call(getType);
            il.LoadString(md.GetOrAddUserString("Rebound"));
        }
        else
        {
            Emit(ILOpCode.Newobj, instanceCtor);
            il.LoadString(md.GetOrAddUserString("Bind"));
        }
    }
    else if (item.Name == "DynamicInvokeImpl") il.OpCode(ILOpCode.Ldnull);
    else if (item.Name != "GetMethodImpl") il.OpCode(ILOpCode.Dup);
    allowed.Add(("Allow" + item.Entry, il.Offset, MetadataTokens.GetToken(Next())));
    Emit(item.Name == ".ctor" ? ILOpCode.Call : ILOpCode.Callvirt, MetadataTokens.EntityHandle(item.Token));
    if (item.Name == ".ctor") Emit(ILOpCode.Callvirt, invoke);
    else if (item.Name == "CombineImpl")
    {
        Emit(ILOpCode.Callvirt, list);
        il.OpCode(ILOpCode.Ldlen);
        il.OpCode(ILOpCode.Conv_i4);
    }
    else if (item.Name == "DynamicInvokeImpl") Emit(ILOpCode.Unbox_any, integer);
    else
    {
        il.OpCode(ILOpCode.Ldnull);
        il.OpCode(ILOpCode.Ceq);
    }
    il.LoadArgument(0);
    il.OpCode(ILOpCode.Xor);
    il.OpCode(ILOpCode.Ret);
    md.AddMethodDefinition(pub, MethodImplAttributes.IL, Name(item.Entry), sig, bodies.AddMethodBody(il), first);
}

var pe = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(md),
    code, deterministicIdProvider: _ => new BlobContentId(id, 0));
var output = new BlobBuilder();
pe.Serialize(output);
byte[] image = output.ToArray();
File.WriteAllBytes(owner + ".dll", image);
var fixture = Assembly.Load(image).GetType(owner, true)!;
var direct = (byte[])image.Clone();
var wrong = (byte[])image.Clone();
using var reader = new PEReader(new MemoryStream(image));
var metadata = reader.GetMetadataReader();
int blobStart = reader.PEHeaders.MetadataStartOffset + metadata.GetHeapMetadataOffset(HeapIndex.Blob);
using var rows = new StreamWriter("cases.tsv");
using var negative = new StreamWriter("negative.tsv");
using var rejected = new StreamWriter("rejections.tsv");
using var sites = new StreamWriter("sites.tsv");
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
foreach (var item in cases)
{
    var method = fixture.GetMethod(item.Entry)!;
    var il = method.GetMethodBody()!.GetILAsByteArray()!;
    var site = item.Site;
    var token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(site + 1));
    var resolved = method.Module.ResolveMethod(token)!;
    if (token != item.Token || il[site] != (item.Name == ".ctor" ? 0x73 : 0x6f) ||
        resolved.DeclaringType!.FullName != "System." + item.Parent || resolved.Name != item.Name ||
        resolved.IsStatic || (resolved.IsConstructor && !resolved.DeclaringType.IsAbstract))
        throw new InvalidDataException(item.Entry);
    var call = method.CreateDelegate<Func<int, int>>();
    if (item.Name == "GetObjectData")
    {
        if (!resolved.IsPublic || !resolved.IsVirtual) throw new InvalidDataException(item.Entry);
        // These two additional images must fail before reaching the virtual
        // slot. Change the call opcode and the value-type marker independently.
        var definition = metadata.GetMethodDefinition(MetadataTokens.MethodDefinitionHandle(method.MetadataToken & 0xffffff));
        var body = reader.GetMethodBody(definition.RelativeVirtualAddress);
        if (!reader.PEHeaders.TryGetDirectoryOffset(new DirectoryEntry(definition.RelativeVirtualAddress, body.Size),
                out var offset)) throw new InvalidDataException(item.Entry);
        int header = image.AsSpan(offset, body.Size).IndexOf(il);
        if (header <= 0) throw new InvalidDataException(item.Entry);
        direct[offset + header + site] = 0x28;
        var member = metadata.GetMemberReference(MetadataTokens.MemberReferenceHandle(token & 0xffffff));
        int blob = blobStart + MetadataTokens.GetHeapOffset(member.Signature);
        byte[] expected = [7, 0x20, 2, 1, 0x12, Ref(info), 0x11, Ref(context)];
        if (!image.AsSpan(blob, expected.Length).SequenceEqual(expected)) throw new InvalidDataException(item.Entry);
        wrong[blob + 6] = 0x12;
        int[] values = inputs.Select(call).ToArray();
        if (!values.SequenceEqual(inputs.Select(x => x ^ 73))) throw new InvalidDataException(item.Entry);
        rows.WriteLine($"{owner}\t{item.Entry}\t{string.Join("\t", values)}");
        sites.WriteLine($"{owner}::{item.Entry}\tIL_{site:X4}\t6F\t{token:X8}\t" +
                        $"{owner}::{item.Entry}\t{method.MetadataToken:X8}");
        continue;
    }
    if (!resolved.IsFamily) throw new InvalidDataException(item.Entry);
    Type? failure = null;
    foreach (int input in inputs)
    {
        try { call(input); throw new InvalidDataException(item.Entry); }
        catch (Exception error) when (error.GetType() == (resolved.IsConstructor
            ? typeof(InvalidOperationException) : typeof(MethodAccessException)))
        {
            failure ??= error.GetType();
            if (failure != error.GetType()) throw;
        }
    }
    var guard = fixture.GetMethod("Reject" + item.Entry)!.CreateDelegate<Func<int, int>>();
    var observed = inputs.Select(guard).ToArray();
    if (observed.Any(result => result != 1)) throw new InvalidDataException(item.Entry);
    negative.WriteLine($"{owner}\tReject{item.Entry}\t{string.Join("\t", observed)}");
    rejected.WriteLine($"{owner}::{item.Entry}\tIL_{site:X4}\t{token:X8}\t{failure!.FullName}");
}
File.WriteAllBytes("direct.dll", direct);
File.WriteAllBytes("wrong.dll", wrong);
using var familyRows = new StreamWriter("family.tsv");
using var familySites = new StreamWriter("family-sites.tsv");
var nestedType = fixture.Assembly.GetType("Callback+Nested", true)!;
var mix = fixture.GetMethod("Mixed")!.CreateDelegate<Func<int, int>>();
File.WriteAllText("mixed.tsv", $"{owner}\tMixed\t{string.Join("\t", inputs.Select(mix))}\n");
for (int i = 0; i < family.Length; ++i)
{
    var source = family[i];
    var site = allowed[i];
    var entry = fixture.GetMethod(site.Wrapper)!;
    var method = nestedType.GetMethod(source.Entry)!;
    var il = method.GetMethodBody()!.GetILAsByteArray()!;
    var token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(site.Offset + 1));
    if (token != source.Token || method.MetadataToken != site.Method ||
        il[site.Offset] != (source.Name == ".ctor" ? 0x28 : 0x6f))
        throw new InvalidDataException(source.Entry);
    var values = inputs.Select(entry.CreateDelegate<Func<int, int>>()).ToArray();
    familyRows.WriteLine($"{owner}\t{site.Wrapper}\t{string.Join("\t", values)}");
    familySites.WriteLine($"Callback+Nested::{source.Entry}\tIL_{site.Offset:X4}\t{il[site.Offset]:X2}\t{token:X8}\t" +
                          $"{owner}::{site.Wrapper}\t{site.Method:X8}");
}
Console.WriteLine($"{Environment.Version} {cases.Count}");
