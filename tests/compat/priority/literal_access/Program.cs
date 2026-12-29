using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Security.Cryptography;

bool address = args is [_, "--address"];
bool store = args is [_, "--store"];
bool caught = address || store || args is [_, "--caught"];
if ((!caught && args.Length != 1) || Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
string imageName = address ? "LiteralAddresses" : store ? "LiteralStores" : caught ? "LiteralLoads" : "LiteralAccess";
var fields = File.ReadAllLines(args[0]).Select(line => line.Split('\t')).ToArray();
if (fields.Length != 46 || fields.Any(r => r.Length != 5)) throw new InvalidDataException();
var md = new MetadataBuilder();
var code = new BlobBuilder();
var bodies = new MethodBodyStreamEncoder(code);
StringHandle S(string s) => md.GetOrAddString(s);
BlobHandle Sig(params byte[] bytes) => md.GetOrAddBlob(bytes);
md.AddModule(0, S(imageName + ".dll"), md.GetOrAddGuid(
    address ? new Guid("2f21c50d-472e-458d-b905-d52943e11218") :
    store ? new Guid("a215e24e-399e-4cdf-9277-8d73bba133fa") : caught
    ? new Guid("8f013be7-c9a2-4590-b992-1b150f9f8c96")
    : new Guid("a41f2c90-30d9-49c7-a626-ea40ccc3a5ad")), default, default);
md.AddAssembly(S(imageName), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.Sha256);
var owners = new Dictionary<string, TypeReferenceHandle>();
var refs = new Dictionary<string, AssemblyReferenceHandle>();
TypeReferenceHandle Ref(string name, string library = "System.Runtime")
{
    string key = library + ":" + name;
    if (owners.TryGetValue(key, out var cached)) return cached;
    if (!refs.TryGetValue(library, out var assembly))
        refs[library] = assembly = md.AddAssemblyReference(S(library), new Version(10, 0, 0, 0), default,
            Sig(Convert.FromHexString("b03f5f7f11d50a3a")), 0, default);
    int dot = name.LastIndexOf('.');
    return owners[key] = md.AddTypeReference(assembly, S(name[..dot]), S(name[(dot + 1)..]));
}

// All TypeRefs in this small image have one-byte TypeDefOrRef coded indices.
byte Index(EntityHandle type)
{
    int index = CodedIndex.TypeDefOrRef(type);
    return index < 128 ? checked((byte)index) : throw new InvalidDataException();
}
var firstMethod = MetadataTokens.MethodDefinitionHandle(1);
var firstField = MetadataTokens.FieldDefinitionHandle(1);
md.AddTypeDefinition(0, default, S("<Module>"), default, firstField, firstMethod);
var local = md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
    default, S(imageName), Ref("System.Object"), firstField, firstMethod);
var constant = md.AddFieldDefinition(FieldAttributes.Public | FieldAttributes.Static |
    FieldAttributes.Literal | FieldAttributes.HasDefault, S("LocalValue"), Sig(6, 8));
md.AddConstant(constant, 73);
var type = Ref("System.Type");
var info = Ref("System.Reflection.FieldInfo");
var fromHandle = md.AddMemberReference(type, S("GetTypeFromHandle"),
    Sig(0, 1, 0x12, Index(type), 0x11, Index(Ref("System.RuntimeTypeHandle"))));
var getField = md.AddMemberReference(type, S("GetField"), Sig(0x20, 1, 0x12, Index(info), 0x0e));
var raw = md.AddMemberReference(info, S("GetRawConstantValue"), Sig(0x20, 0, 0x1c));
var int32 = Ref("System.Int32");
var character = Ref("System.Char");
void Emit(string name, Action<InstructionEncoder> write)
{
    var il = new InstructionEncoder(new BlobBuilder());
    write(il);
    il.LoadArgument(0);
    il.OpCode(ILOpCode.Xor);
    il.OpCode(ILOpCode.Ret);
    md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
        S(name), Sig(0, 1, 8, 8), bodies.AddMethodBody(il, maxStack: 2), MetadataTokens.ParameterHandle(1));
}
void Reflect(string method, EntityHandle owner, string field, TypeReferenceHandle primitive) =>
    Emit(method, il => {
        il.OpCode(ILOpCode.Ldtoken); il.Token(owner);
        il.Call(fromHandle);
        il.LoadString(md.GetOrAddUserString(field));
        il.OpCode(ILOpCode.Callvirt); il.Token(getField);
        il.OpCode(ILOpCode.Callvirt); il.Token(raw);
        il.OpCode(ILOpCode.Unbox_any); il.Token(primitive);
    });

// A return from the load must never produce the same value as a caught exception.
void CatchMissing(string name, MethodDefinitionHandle load)
{
    var flow = new ControlFlowBuilder();
    var il = new InstructionEncoder(new BlobBuilder(), flow);
    var start = il.DefineLabel();
    var handler = il.DefineLabel();
    var done = il.DefineLabel();
    il.MarkLabel(start);
    il.LoadArgument(0);
    il.Call(load);
    il.OpCode(ILOpCode.Pop);
    il.LoadConstantI4(0);
    il.StoreLocal(0);
    il.Branch(ILOpCode.Leave_s, done);
    il.MarkLabel(handler);
    il.OpCode(ILOpCode.Pop);
    il.LoadConstantI4(1);
    il.StoreLocal(0);
    il.Branch(ILOpCode.Leave_s, done);
    il.MarkLabel(done);
    il.LoadLocal(0);
    il.LoadArgument(0);
    il.OpCode(ILOpCode.Xor);
    il.OpCode(ILOpCode.Ret);
    flow.AddCatchRegion(start, handler, handler, done, Ref("System.MissingFieldException"));
    var locals = md.AddStandaloneSignature(Sig(7, 1, 8));
    md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
        S(name), Sig(0, 1, 8, 8), bodies.AddMethodBody(il, 2, locals), MetadataTokens.ParameterHandle(1));
}

for (int i = 0; i < fields.Length; ++i)
{
    var row = fields[i];
    var assembly = new AssemblyName(row[1]);
    if (assembly.Name is not ("System.Runtime" or "Microsoft.CSharp") ||
        row[1] != assembly.Name + ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a")
        throw new InvalidDataException(row[1]);
    var owner = Ref(row[2], assembly.Name);
    bool isChar = row[2] == "System.Char";
    if (row[4] != (isChar ? "Char" : $"valuetype [{assembly.Name}]{row[2]}"))
        throw new InvalidDataException(row[4]);
    var field = md.AddMemberReference(owner, S(row[3]), isChar ? Sig(6, 3) : Sig(6, 0x11, Index(owner)));
    if (caught)
    {
        // The CLR may resolve a missing field before entering the callee's try.
        // Catch at the call site, leaving the original ldsfld body unchanged.
        Emit($"Load{i:D2}", il => {
            if (store) il.LoadArgument(0);
            il.OpCode(address ? ILOpCode.Ldsflda : store ? ILOpCode.Stsfld : ILOpCode.Ldsfld);
            il.Token(field);
            if (address) il.OpCode(ILOpCode.Pop);
            if (address || store) il.LoadConstantI4(0);
        });
        CatchMissing($"F{i:D2}", MetadataTokens.MethodDefinitionHandle(2 * i + 1));
    }
    else
    {
        Reflect($"R{i:D2}", owner, row[3], isChar ? character : int32);
        Emit($"F{i:D2}", il => { il.OpCode(ILOpCode.Ldsfld); il.Token(field); });
    }
}
if (!caught)
{
    Reflect("LocalRaw", local, "LocalValue", int32);
    var empty = md.AddMemberReference(Ref("System.String"), S("Empty"), Sig(6, 0x0e));
    Emit("Control", il => {
        il.OpCode(ILOpCode.Ldsfld); il.Token(empty);
        il.OpCode(ILOpCode.Ldnull); il.OpCode(ILOpCode.Ceq);
    });
}

var pe = new ManagedPEBuilder(new PEHeaderBuilder(imageCharacteristics:
    Characteristics.ExecutableImage | Characteristics.Dll), new MetadataRootBuilder(md), code,
    deterministicIdProvider: blobs => {
        using var hash = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
        foreach (var blob in blobs) hash.AppendData(blob.GetBytes());
        return BlobContentId.FromHash(hash.GetHashAndReset());
    });
var image = new BlobBuilder();
pe.Serialize(image);
var bytes = image.ToArray();
File.WriteAllBytes(imageName + ".dll", bytes);
var probe = Assembly.Load(bytes).GetType(imageName, true)!;
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
void Check(string name, int? reference)
{
    var method = probe.GetMethod(name)!;
    var il = method.GetMethodBody()!.GetILAsByteArray()!;
    if (caught)
    {
        var clause = method.GetMethodBody()!.ExceptionHandlingClauses.Single();
        if (clause.Flags != ExceptionHandlingClauseOptions.Clause ||
            clause.CatchType != typeof(MissingFieldException) ||
            clause.TryOffset != 0 || clause.TryLength != 11 ||
            clause.HandlerOffset != 11 || clause.HandlerLength != 5)
            throw new InvalidDataException("unexpected exception region");
        var callee = probe.GetMethod("Load" + name[1..])!;
        byte[] body = callee.GetMethodBody()!.GetILAsByteArray()!;
        byte fieldId = (byte)(4 + int.Parse(name[1..]));
        byte[] expectedBody = address ? [0x7f, fieldId, 0, 0, 0x0a, 0x26, 0x16, 2, 0x61, 0x2a] :
            store ? [2, 0x80, fieldId, 0, 0, 0x0a, 0x16, 2, 0x61, 0x2a] :
            [0x7e, fieldId, 0, 0, 0x0a, 2, 0x61, 0x2a];
        if (callee.MetadataToken != method.MetadataToken - 1 || !body.SequenceEqual(expectedBody))
            throw new InvalidDataException("unexpected load body");
    }
    var call = method.CreateDelegate<Func<int, int>>();
    var results = new List<string>();
    foreach (var x in inputs)
    {
        try
        {
            int value = call(x);
            if (reference is not int expected || value != (expected ^ x)) throw new InvalidDataException(name);
            results.Add(value.ToString());
        }
        catch (MissingFieldException) when (!reference.HasValue) { results.Add("MissingFieldException"); }
    }
    Console.WriteLine($"{name}\t{method.MetadataToken:X8}\t{Convert.ToHexString(il)}\t{string.Join('\t', results)}");
}

for (int i = 0; i < fields.Length; ++i)
{
    var row = fields[i];
    var owner = Assembly.Load(row[1]).GetType(row[2], true)!;
    var field = owner.GetField(row[3], BindingFlags.Static | BindingFlags.Public | BindingFlags.DeclaredOnly)!;
    if (!field.IsLiteral || field.FieldType != owner) throw new InvalidDataException(row[3]);
    var value = field.GetRawConstantValue();
    if (value is not int and not char) throw new InvalidDataException(row[3]);
    if (!caught) Check($"R{i:D2}", Convert.ToInt32(value));
    Check($"F{i:D2}", caught ? 1 : null);
}
if (!caught)
{
    Check("LocalRaw", 73);
    Check("Control", 0);
}
