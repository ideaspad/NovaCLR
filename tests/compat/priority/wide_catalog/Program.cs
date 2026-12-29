using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Security.Cryptography;

if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
if (args is ["--manifest", var pack, var path])
{
    ReferenceFields.WriteManifest(pack, path);
    return;
}

bool caught = args is [_, "--caught"];
if (!caught && args.Length != 1) throw new InvalidOperationException();
string imageName = caught ? "WideLoads" : "WideAccess";
var fields = File.ReadAllLines(args[0]).Select(line => line.Split('\t')).ToArray();
if (fields.Length != 69 || fields.Any(r => r.Length != 5)) throw new InvalidDataException();
var md = new MetadataBuilder();
var code = new BlobBuilder();
var bodies = new MethodBodyStreamEncoder(code);
StringHandle S(string s) => md.GetOrAddString(s);
BlobHandle Sig(params byte[] bytes) => md.GetOrAddBlob(bytes);
md.AddModule(0, S(imageName + ".dll"), md.GetOrAddGuid(caught
    ? new Guid("9458d506-9cbd-44b2-b62a-29ee76674674")
    : new Guid("5d5aee0e-0b65-4b5c-bb2f-bc828712390d")), default, default);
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
void Reflect(string method, EntityHandle owner, string field, TypeReferenceHandle primitive, bool high = false) =>
    Emit(method, il => {
        il.OpCode(ILOpCode.Ldtoken); il.Token(owner);
        il.Call(fromHandle);
        il.LoadString(md.GetOrAddUserString(field));
        il.OpCode(ILOpCode.Callvirt); il.Token(getField);
        il.OpCode(ILOpCode.Callvirt); il.Token(raw);
        il.OpCode(ILOpCode.Unbox_any); il.Token(primitive);
        if (primitive != int32) {
            if (high) { il.LoadConstantI4(32); il.OpCode(ILOpCode.Shr_un); }
            il.OpCode(ILOpCode.Conv_i4);
        }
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
    var assembly = new AssemblyName(row[0]);
    if (row[0] != assembly.Name + ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a" ||
        row[3] is not ("Int64" or "UInt64" or "Int64Enum" or "UInt64Enum"))
        throw new InvalidDataException(row[0]);
    var owner = Ref(row[1], assembly.Name!);
    var isEnum = row[3].EndsWith("Enum");
    byte tag = row[3].StartsWith("UInt64") ? (byte)11 : (byte)10;
    var field = md.AddMemberReference(owner, S(row[2]), isEnum ? Sig(6, 0x11, Index(owner)) : Sig(6, tag));
    if (caught)
    {
        // The CLR may resolve a missing field before entering the callee's try.
        // Catch at the call site, leaving the original ldsfld body unchanged.
        Emit($"Load{i:D2}", il => { il.OpCode(ILOpCode.Ldsfld); il.Token(field); il.OpCode(ILOpCode.Conv_i4); });
        CatchMissing($"F{i:D2}", MetadataTokens.MethodDefinitionHandle(2 * i + 1));
    }
    else
    {
        var primitive = Ref(tag == 10 ? "System.Int64" : "System.UInt64");
        Reflect($"L{i:D2}", owner, row[2], primitive);
        Reflect($"H{i:D2}", owner, row[2], primitive, true);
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
void Check(string name, int reference)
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
        if (callee.MetadataToken != method.MetadataToken - 1 ||
            !body.SequenceEqual(new byte[] { 0x7e, (byte)(4 + int.Parse(name[1..])), 0, 0, 0x0a, 0x69, 2, 0x61, 0x2a }))
            throw new InvalidDataException("unexpected load body");
    }
    var call = method.CreateDelegate<Func<int, int>>();
    var results = new List<string>();
    foreach (var x in inputs)
    {
        int value = call(x);
        if (value != (reference ^ x)) throw new InvalidDataException(name);
        results.Add(value.ToString());
    }
    Console.WriteLine($"{name}\t{method.MetadataToken:X8}\t{Convert.ToHexString(il)}\t{string.Join('\t', results)}");
}

for (int i = 0; i < fields.Length; ++i)
{
    var row = fields[i];
    var owner = Assembly.Load(row[0]).GetType(row[1], true)!;
    var field = owner.GetField(row[2], BindingFlags.Static | BindingFlags.Public | BindingFlags.DeclaredOnly)!;
    var value = field.GetRawConstantValue();
    ulong bits = value switch { long n => unchecked((ulong)n), ulong n => n, _ => throw new InvalidDataException() };
    var primitive = row[3].StartsWith("UInt64") ? typeof(ulong) : typeof(long);
    bool isEnum = row[3].EndsWith("Enum");
    if (!field.IsLiteral || field.FieldType != (isEnum ? owner : primitive) ||
        isEnum != owner.IsEnum || (isEnum && Enum.GetUnderlyingType(owner) != primitive) ||
        value.GetType() != primitive || bits != ulong.Parse(row[4]))
        throw new InvalidDataException(row[2]);
    if (caught) Check($"F{i:D2}", 1);
    else { Check($"L{i:D2}", unchecked((int)bits)); Check($"H{i:D2}", unchecked((int)(bits >> 32))); }
}
if (!caught)
{
    Check("LocalRaw", 73);
    Check("Control", 0);
}
