using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

// The two AssemblyRefs form a cycle. Emitting both signatures directly avoids
// substituting a bootstrap DLL for one end of the cycle during compilation.
static void Emit(string folder, string side, int salt, int major, bool closed = false, bool forward = false)
{
    string other = side == "Left" ? "Right" : "Left";
    string name = "Cycle" + side;
    var metadata = new MetadataBuilder();
    var mvid = new Guid(salt, (short)major, (short)side.Length, new byte[8]);
    StringHandle S(string text) => metadata.GetOrAddString(text);
    var module = metadata.AddModule(0, S(name + ".dll"), metadata.GetOrAddGuid(mvid), default, default);
    metadata.AddAssembly(S(name), new Version(major, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
    var runtime = Assembly.Load("System.Runtime").GetName();
    var system = metadata.AddAssemblyReference(S(runtime.Name!), runtime.Version!, default,
        metadata.GetOrAddBlob(runtime.GetPublicKeyToken()!), 0, default);
    var root = metadata.AddTypeReference(system, S("System"), S("Object"));
    var dependency = metadata.AddAssemblyReference(S("Cycle" + (forward ? "Head" : other)), new Version(1, 0, 0, 0),
        default, default, 0, default);
    var peer = metadata.AddTypeReference(dependency, S("Ring"), S(other));
    if (closed && side == "Right")
    {
        var owner = metadata.AddAssemblyReference(S("CycleOwner"), new Version(1, 0, 0, 0),
            default, default, 0, default);
        root = metadata.AddTypeReference(owner, S("Ring"), S("Owner"));
    }
    var field = MetadataTokens.FieldDefinitionHandle(1);
    var method = MetadataTokens.MethodDefinitionHandle(1);
    metadata.AddTypeDefinition(0, default, S("<Module>"), default, field, method);
    var flags = TypeAttributes.Public | TypeAttributes.Abstract;
    if (side != "Owner") flags |= TypeAttributes.Sealed;
    metadata.AddTypeDefinition(flags, S("Ring"), S(side), root, field, method);
    metadata.AddFieldDefinition(FieldAttributes.Static | FieldAttributes.Private, S("counter"),
        metadata.GetOrAddBlob(new byte[] { 0x06, 0x08 }));
    var signature = metadata.GetOrAddBlob(new byte[] { 0, 1, 8, 8 });
    MemberReferenceHandle Target(string member) => metadata.AddMemberReference(peer, S(member), signature);
    var bodies = new BlobBuilder();
    var encoder = new MethodBodyStreamEncoder(bodies);
    BlobHandle Generic() => metadata.GetOrAddBlob(new byte[] { 0x10, 1, 2, 8, 0x1e, 0, 8 });
    void Define(string member, Action<InstructionEncoder> body, bool generic = false)
    {
        var il = new InstructionEncoder(new BlobBuilder(), new ControlFlowBuilder());
        body(il);
        il.OpCode(ILOpCode.Ret);
        var definition = metadata.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static,
            MethodImplAttributes.IL, S(member), generic ? Generic() : signature, encoder.AddMethodBody(il, 2),
            MetadataTokens.ParameterHandle(1));
        if (generic) metadata.AddGenericParameter(definition, 0, S("T"), 0);
    }
    Define("Run", il =>
    {
        il.LoadArgument(0);
        il.Call(Target("Relay"));
        il.LoadConstantI4(salt);
        il.OpCode(ILOpCode.Add);
    });
    Define("Relay", il =>
    {
        il.LoadArgument(0);
        il.Call(Target("Leaf"));
        il.LoadConstantI4(salt);
        il.OpCode(ILOpCode.Xor);
    });
    Define("Leaf", il =>
    {
        il.LoadArgument(0);
        il.LoadConstantI4(salt);
        il.OpCode(ILOpCode.Xor);
    });
    Define("Bounce", il =>
    {
        var again = il.DefineLabel();
        il.LoadArgument(0);
        il.LoadConstantI4(0);
        il.Branch(ILOpCode.Bgt_s, again);
        il.LoadConstantI4(salt);
        il.OpCode(ILOpCode.Ret);
        il.MarkLabel(again);
        il.LoadArgument(0);
        il.LoadConstantI4(1);
        il.OpCode(ILOpCode.Sub);
        il.Call(Target("Bounce"));
        il.LoadConstantI4(salt);
        il.OpCode(ILOpCode.Add);
    });
    Define("Advance", il =>
    {
        il.OpCode(ILOpCode.Ldsfld);
        il.Token(field);
        il.LoadArgument(0);
        il.OpCode(ILOpCode.Add);
        il.OpCode(ILOpCode.Dup);
        il.OpCode(ILOpCode.Stsfld);
        il.Token(field);
    });
    if (forward)
    {
        // The same argument can be encoded as a TypeDef or a Module-scoped TypeRef.
        var local = metadata.AddTypeReference(module, S("Ring"), S("Tag"));
        foreach (string wrapper in new[] { "ByDef", "ByRef", "BaseDef", "BaseRef" })
            Define(wrapper, il =>
            {
                il.LoadArgument(0);
                il.LoadArgument(0);
                il.LoadConstantI4(salt);
                il.OpCode(ILOpCode.Xor);
                var member = metadata.AddMemberReference(peer,
                    S(wrapper.StartsWith("Base", StringComparison.Ordinal) ? "Inherited" : "Direct"), Generic());
                var spec = new BlobBuilder();
                spec.WriteBytes(new byte[] { 10, 1, 0x11 });
                spec.WriteCompressedInteger(CodedIndex.TypeDefOrRef(wrapper.EndsWith("Ref", StringComparison.Ordinal)
                    ? local : MetadataTokens.TypeDefinitionHandle(3)));
                il.Call(metadata.AddMethodSpecification(member, metadata.GetOrAddBlob(spec)));
            });
        var basis = metadata.AddTypeReference(system, S("System"), S("Enum"));
        metadata.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Sealed, S("Ring"), S("Tag"), basis,
            MetadataTokens.FieldDefinitionHandle(2), MetadataTokens.MethodDefinitionHandle(10));
        metadata.AddFieldDefinition(FieldAttributes.Public | FieldAttributes.SpecialName | FieldAttributes.RTSpecialName,
            S("value__"), metadata.GetOrAddBlob(new byte[] { 6, 8 }));
    }
    else if (closed && side == "Left")
    {
        // All three MemberRefs name Right. The last two definitions live on Owner.
        foreach (string memberName in new[] { "Direct", "Inherited", "Return" })
            Define(memberName, il =>
            {
                il.LoadArgument(0);
                il.LoadArgument(0);
                var member = metadata.AddMemberReference(peer, S(memberName), Generic());
                il.Call(metadata.AddMethodSpecification(member, metadata.GetOrAddBlob(new byte[] { 10, 1, 8 })));
            });
    }
    else if (closed)
    {
        Define(side == "Right" ? "Direct" : "Inherited", il =>
        {
            il.LoadArgument(1);
            il.LoadConstantI4(salt);
            il.OpCode(ILOpCode.Xor);
        }, true);
        if (side == "Owner") Define("Return", il =>
        {
            il.LoadArgument(1);
            il.Call(Target("Leaf"));
        }, true);
    }
    var image = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(metadata),
        bodies, deterministicIdProvider: _ => new BlobContentId(mvid, 0));
    var bytes = new BlobBuilder();
    image.Serialize(bytes);
    Directory.CreateDirectory(folder);
    File.WriteAllBytes(Path.Combine(folder, name + ".dll"), bytes.ToArray());
}

static void Forwarder(string output, string name, string next, int salt)
{
    var rows = new MetadataBuilder();
    var version = new Version(1, 0, 0, 0);
    var mvid = new Guid(salt, 1, 0, new byte[8]);
    StringHandle S(string text) => rows.GetOrAddString(text);
    rows.AddModule(0, S(name + ".dll"), rows.GetOrAddGuid(mvid), default, default);
    rows.AddAssembly(S(name), version, default, default, 0, AssemblyHashAlgorithm.None);
    rows.AddTypeDefinition(0, default, S("<Module>"), default,
        MetadataTokens.FieldDefinitionHandle(1), MetadataTokens.MethodDefinitionHandle(1));
    var target = rows.AddAssemblyReference(S(next), version, default, default, 0, default);
    rows.AddExportedType((TypeAttributes)0x00200000, S("Ring"), S("Right"), target, 0);
    var image = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(rows),
        new BlobBuilder(), deterministicIdProvider: _ => new BlobContentId(mvid, 0));
    var bytes = new BlobBuilder();
    image.Serialize(bytes);
    File.WriteAllBytes(Path.Combine(output, name + ".dll"), bytes.ToArray());
}

static void ObserveForwarded(string output, string senderGroup)
{
    var context = new AssemblyLoadContext("forward", isCollectible: true);
    Assembly Load(string group, string side)
    {
        using var stream = File.OpenRead(Path.Combine(output, group, "Cycle" + side + ".dll"));
        return context.LoadFromStream(stream);
    }
    var basis = Load("closed", "Owner");
    var direct = Load("closed", "Right");
    Load("forward", "Middle");
    var head = Load("forward", "Head");
    var sender = Load(senderGroup, "Left");
    if (head.GetType("Ring.Right", true) != direct.GetType("Ring.Right", true))
        throw new InvalidOperationException("incorrect forwarding path");
    var type = sender.GetType("Ring.Left", true)!;
    foreach (string wrapper in new[] { "ByDef", "ByRef", "BaseDef", "BaseRef" })
    {
        var entry = type.GetMethod(wrapper)!;
        var il = entry.GetMethodBody()!.GetILAsByteArray()!;
        int token = BitConverter.ToInt32(il, il.Length - 5);
        var target = (MethodInfo)entry.Module.ResolveMethod(token)!;
        if (il[^6] != 0x28 || token >> 24 != 0x2b || target.GetGenericArguments().Single() != sender.GetType("Ring.Tag", true) ||
            target.Module.Assembly != (wrapper.StartsWith("Base", StringComparison.Ordinal) ? basis : direct))
            throw new InvalidOperationException("wrong forwarded declaration or argument");
        Console.WriteLine($"{senderGroup}\t{wrapper}\t{target.DeclaringType!.FullName}\t{entry.CreateDelegate<Func<int, int>>()(3)}");
    }
    context.Unload();
}

[MethodImpl(MethodImplOptions.NoInlining)]
static WeakReference Observe(string path, int generation)
{
    var owner = new AssemblyLoadContext("registered-cycle", isCollectible: true);
    var weak = new WeakReference(owner);
    var sides = new[] { "Left", "Right" };
    var assemblies = new Dictionary<string, Assembly>();
    foreach (var side in generation == 0 ? sides : sides.Reverse())
    {
        using var bytes = File.OpenRead(Path.Combine(path, "Cycle" + side + ".dll"));
        assemblies.Add(side, owner.LoadFromStream(bytes));
    }
    foreach (string side in sides)
    {
        var assembly = assemblies[side];
        var other = assemblies[side == "Left" ? "Right" : "Left"];
        var request = assembly.GetReferencedAssemblies().Single(a => a.Name == other.GetName().Name);
        if (request.FullName != other.FullName || owner.LoadFromAssemblyName(request) != other ||
            AssemblyLoadContext.GetLoadContext(assembly) != owner)
            throw new InvalidOperationException("incorrect cycle binding");
        var type = assembly.GetType("Ring." + side, throwOnError: true)!;
        foreach (string name in new[] { "Run", "Relay", "Leaf", "Bounce", "Advance" })
        {
            var invoke = type.GetMethod(name)!.CreateDelegate<Func<int, int>>();
            int[] inputs = name switch
            {
                "Bounce" => [0, 1, 2, 7, 63],
                "Advance" => [3, 0, 5, -2, 0],
                _ => [0, 1, -1, int.MinValue, int.MaxValue]
            };
            Console.WriteLine(string.Join("\t", new[] { generation.ToString(), side, name }
                .Concat(inputs.Select(x => invoke(x).ToString()))));
        }
    }
    owner.Unload();
    return weak;
}

if (args.Length != 1 || Environment.Version.ToString() != "10.0.14")
    throw new InvalidOperationException("expected Microsoft.NETCore.App 10.0.14 and output folder");
Console.WriteLine(Environment.Version);
string output = args[0];
string closed = Path.Combine(output, "closed");
var owner = new AssemblyLoadContext("closed", isCollectible: true);
foreach ((string side, int salt) in new[] { ("Owner", 93), ("Right", 75), ("Left", 58) })
{
    Emit(closed, side, salt, 1, true);
    using var stream = File.OpenRead(Path.Combine(closed, "Cycle" + side + ".dll"));
    owner.LoadFromStream(stream);
}
var sender = owner.Assemblies.Single(a => a.GetName().Name == "CycleLeft").GetType("Ring.Left", true)!;
foreach (string name in new[] { "Direct", "Inherited", "Return" })
{
    var entry = sender.GetMethod(name)!;
    var il = entry.GetMethodBody()!.GetILAsByteArray()!;
    int token = BitConverter.ToInt32(il, 3);
    var target = (MethodInfo)entry.Module.ResolveMethod(token)!;
    if (il[2] != 0x28 || token >> 24 != 0x2b || target.GetGenericArguments().Single() != typeof(int))
        throw new InvalidOperationException("expected a closed Int32 MethodSpec");
    Console.WriteLine($"closed\t{name}\t{target.DeclaringType!.FullName}\t{entry.CreateDelegate<Func<int, int>>()(3)}");
}
owner.Unload();
string forwarded = Path.Combine(output, "forward");
Emit(forwarded, "Left", 13, 1, forward: true);
Emit(Path.Combine(output, "alternate"), "Left", 31, 1, forward: true);
Forwarder(forwarded, "CycleHead", "CycleMiddle", 121);
Forwarder(forwarded, "CycleMiddle", "CycleRight", 122);
ObserveForwarded(output, "forward");
ObserveForwarded(output, "alternate");
Emit(Path.Combine(output, "decoy"), "Left", 83, 2);
Emit(Path.Combine(output, "decoy"), "Right", 97, 2);
for (int generation = 0; generation < 2; ++generation)
{
    string pair = Path.Combine(output, generation.ToString());
    Emit(pair, "Left", generation == 0 ? 17 : 43, 1);
    Emit(pair, "Right", generation == 0 ? 37 : 71, 1);
    var weak = Observe(pair, generation);
    for (int i = 0; i < 10 && weak.IsAlive; ++i)
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
        GC.Collect();
    }
    if (weak.IsAlive) throw new InvalidOperationException("retired load context is still alive");
    Console.WriteLine($"collected\t{generation}");
}
