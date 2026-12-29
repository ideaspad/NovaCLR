using System.Buffers.Binary;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.InteropServices;

var md = new MetadataBuilder();
var code = new BlobBuilder();
var bodies = new MethodBodyStreamEncoder(code);
var id = new Guid("83bd33cb-5bbb-4264-bfd1-55ec2e28e313");
StringHandle Name(string name) => md.GetOrAddString(name);
BlobHandle Sig(params byte[] bytes) => md.GetOrAddBlob(bytes);
md.AddModule(0, Name("PlatformRefs.dll"), md.GetOrAddGuid(id), default, default);
md.AddAssembly(Name("PlatformRefs"), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
var runtime = md.AddAssemblyReference(Name("System.Runtime"), new Version(10, 0, 0, 0), default,
    md.GetOrAddBlob(Convert.FromHexString("B03F5F7F11D50A3A")), 0, default);
TypeReferenceHandle Ref(Type type) => md.AddTypeReference(runtime, Name(type.Namespace!), Name(type.Name));
var obj = Ref(typeof(object));
var str = Ref(typeof(string));
var platform = Ref(typeof(OSPlatform));
var platformId = Ref(typeof(PlatformID));
var version = Ref(typeof(Version));
var system = Ref(typeof(OperatingSystem));
var field = MetadataTokens.FieldDefinitionHandle(1);
var method = MetadataTokens.MethodDefinitionHandle(1);
md.AddTypeDefinition(0, default, Name("<Module>"), default, field, method);
md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed, default,
    Name("PlatformRefs"), obj, field, method);
byte Enc(TypeReferenceHandle type) => checked((byte)CodedIndex.TypeDefOrRef(type));
var local = md.AddStandaloneSignature(Sig(7, 1, 0x11, Enc(platform)));
var text = Sig(0x20, 0, 0x0e);
var hash = Sig(0x20, 0, 8);
var equals = Sig(0x20, 1, 2, 0x1c);
var compare = Sig(0x20, 1, 8, 0x1c);
var entries = new (string Entry, Type Type, TypeReferenceHandle Owner, string Name, BlobHandle Signature)[]
{
    ("PlatformText", typeof(OSPlatform), platform, "ToString", text),
    ("PlatformHash", typeof(OSPlatform), platform, "GetHashCode", hash),
    ("PlatformEquals", typeof(OSPlatform), platform, "Equals", equals),
    ("SystemText", typeof(OperatingSystem), system, "ToString", text),
    ("VersionText", typeof(Version), version, "ToString", text),
    ("VersionHash", typeof(Version), version, "GetHashCode", hash),
    ("VersionEquals", typeof(Version), version, "Equals", equals),
    ("VersionCompare", typeof(Version), version, "CompareTo", compare)
};
var targets = entries.Select(e => md.AddMemberReference(e.Owner, Name(e.Name), e.Signature)).ToArray();
var windows = md.AddMemberReference(platform, Name("get_Windows"), Sig(0, 0, 0x11, Enc(platform)));
var makeVersion = md.AddMemberReference(version, Name(".ctor"), Sig(0x20, 2, 1, 8, 8));
var makeSystem = md.AddMemberReference(system, Name(".ctor"),
    Sig(0x20, 2, 1, 0x11, Enc(platformId), 0x12, Enc(version)));
var equalText = md.AddMemberReference(str, Name("op_Equality"), Sig(0, 2, 2, 0x0e, 0x0e));
var offsets = new int[entries.Length];
var expected = new List<string>();
for (int i = 0; i < entries.Length; i++)
{
    var e = entries[i];
    var il = new InstructionEncoder(new BlobBuilder());
    var calls = new List<string>();
    void Emit(MemberReferenceHandle member, ILOpCode op = ILOpCode.Call)
    {
        var label = "PlatformRefs::" + e.Entry;
        calls.Add($"{label}\tIL_{il.Offset:X4}\t{(int)op:X2}\t{MetadataTokens.GetToken(member):X8}\t{label}\t{0x06000001+i:X8}");
        il.OpCode(op);
        il.Token(member);
    }
    void Construct(int minor)
    {
        il.LoadConstantI4(1);
        il.LoadConstantI4(minor);
        Emit(makeVersion, ILOpCode.Newobj);
    }
    if (e.Owner == platform)
    {
        if (e.Signature != hash)
        {
            Emit(windows);
            il.StoreLocal(0);
        }
        il.LoadLocalAddress(0);
        if (e.Signature == equals)
        {
            Emit(windows);
            il.OpCode(ILOpCode.Box);
            il.Token(platform);
        }
    }
    else
    {
        if (e.Owner == system) il.LoadConstantI4((int)PlatformID.Unix);
        Construct(2);
        if (e.Owner == system) Emit(makeSystem, ILOpCode.Newobj);
        if (e.Signature == equals || e.Signature == compare) Construct(e.Signature == equals ? 2 : 1);
    }
    offsets[i] = il.Offset;
    Emit(targets[i]);
    if (e.Signature == text)
    {
        il.LoadString(md.GetOrAddUserString(e.Owner == platform ? "WINDOWS" : e.Owner == system ? "Unix 1.2" : "1.2"));
        Emit(equalText);
    }
    else if (e.Signature == hash)
    {
        // Hashing a named platform is randomized. The default struct hashes to zero.
        il.LoadConstantI4(e.Owner == platform ? 0 : new Version(1, 2).GetHashCode());
        il.OpCode(ILOpCode.Ceq);
    }
    il.LoadArgument(0);
    il.OpCode(ILOpCode.Xor);
    il.OpCode(ILOpCode.Ret);
    md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL, Name(e.Entry),
        Sig(0, 1, 8, 8), bodies.AddMethodBody(il, 4, e.Owner == platform ? local : default, MethodBodyAttributes.InitLocals),
        MetadataTokens.ParameterHandle(1));
    for (int n = 0; n < 5; n++) expected.AddRange(calls);
}
var pe = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(md),
    code, deterministicIdProvider: _ => new BlobContentId(id, 0));
var output = new BlobBuilder();
pe.Serialize(output);
byte[] image = output.ToArray();
File.WriteAllBytes("PlatformRefs.dll", image);
var owner = Assembly.Load(image).GetType("PlatformRefs", true)!;
var inputs = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
var cases = new List<string>();
var sites = new List<string>();
for (int i = 0; i < entries.Length; i++)
{
    var e = entries[i];
    var entry = owner.GetMethod(e.Entry)!;
    byte[] body = entry.GetMethodBody()!.GetILAsByteArray()!;
    int token = BinaryPrimitives.ReadInt32LittleEndian(body.AsSpan(offsets[i] + 1));
    var target = (MethodInfo)entry.Module.ResolveMethod(token)!;
    var parameters = e.Signature == equals || e.Signature == compare ? new[] { typeof(object) } : Type.EmptyTypes;
    var result = e.Signature == text ? typeof(string) : e.Signature == equals ? typeof(bool) : typeof(int);
    if (body[offsets[i]] != 0x28 || token != 0x0a000001 + i || entry.MetadataToken != 0x06000001 + i ||
        target.DeclaringType != e.Type || target.Name != e.Name || !target.IsPublic || target.IsStatic ||
        target.ReturnType != result || !target.GetParameters().Select(p => p.ParameterType).SequenceEqual(parameters))
        throw new InvalidDataException(e.Entry + " signature mismatch");
    var values = inputs.Select(entry.CreateDelegate<Func<int, int>>()).ToArray();
    if (!values.SequenceEqual(inputs.Select(x => x ^ 1))) throw new InvalidDataException(e.Entry + " mismatch");
    cases.Add($"PlatformRefs\t{e.Entry}\t{string.Join("\t", values)}");
    var label = "PlatformRefs::" + e.Entry;
    sites.Add($"{label}\tIL_{offsets[i]:X4}\t28\t{token:X8}\t{label}\t{entry.MetadataToken:X8}");
}
File.WriteAllLines("cases.tsv", cases);
File.WriteAllLines("sites.tsv", sites);
File.WriteAllLines("expected.tsv", expected);
Console.WriteLine($"{Environment.Version} {entries.Length}");
