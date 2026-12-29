using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.Loader;
using System.Text;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.Major != 10 || args.Length != 2)
{
    throw new InvalidDataException("Expected .NET 10, forwarder inputs and output directory");
}
string forwarders = args[0], output = args[1];
Directory.CreateDirectory(output);
var runtime = Assembly.Load("System.Runtime").GetName();
Version version = new(1, 2, 3, 4);
int[] inputs = [int.MinValue, -13, 0, 19, int.MaxValue];

// The same caller references Facade, not Impl. Both implementations have
// identical assembly identities, TypeDef rows, MethodDef rows and signatures.
void Emit(string file, int? bias)
{
    bool caller = bias == null;
    string name = caller ? "Caller" : "Impl";
    var metadata = new MetadataBuilder();
    var id = new Guid(System.Security.Cryptography.SHA256.HashData(Encoding.UTF8.GetBytes(file))[..16]);
    metadata.AddModule(0, metadata.GetOrAddString(name + ".dll"), metadata.GetOrAddGuid(id), default, default);
    metadata.AddAssembly(metadata.GetOrAddString(name), version, default, default, 0, AssemblyHashAlgorithm.None);
    var system = metadata.AddAssemblyReference(metadata.GetOrAddString(runtime.Name!), runtime.Version!,
        default, metadata.GetOrAddBlob(runtime.GetPublicKeyToken()!), 0, default);
    var parent = metadata.AddTypeReference(system, metadata.GetOrAddString("System"),
        metadata.GetOrAddString("Object"));
    var firstField = MetadataTokens.FieldDefinitionHandle(1);
    var firstMethod = MetadataTokens.MethodDefinitionHandle(1);
    metadata.AddTypeDefinition(0, default, metadata.GetOrAddString("<Module>"), default, firstField, firstMethod);
    var ns = metadata.GetOrAddString("Example");
    var outer = metadata.GetOrAddString("Outer");
    var owner = metadata.AddTypeDefinition(TypeAttributes.Public, ns,
        caller ? metadata.GetOrAddString("Entry") : outer, parent, firstField, firstMethod);
    var signature = metadata.GetOrAddBlob(new byte[] { 0, 1, 8, 8 });
    var apply = metadata.GetOrAddString("Apply");
    var resources = new BlobBuilder();
    var il = new InstructionEncoder(new BlobBuilder());
    il.LoadArgument(0);
    if (caller)
    {
        var facade = metadata.AddAssemblyReference(metadata.GetOrAddString("Facade"), version,
            default, default, 0, default);
        var target = metadata.AddTypeReference(facade, ns, outer);
        il.Call(metadata.AddMemberReference(target, apply, signature));
        il.LoadConstantI4(5);
        il.OpCode(ILOpCode.Xor);
    }
    else
    {
        var nested = metadata.AddTypeDefinition(TypeAttributes.NestedPublic, default,
            metadata.GetOrAddString("Inner"), parent, firstField, MetadataTokens.MethodDefinitionHandle(2));
        metadata.AddNestedType(nested, owner);
        metadata.AddManifestResource(ManifestResourceAttributes.Public, metadata.GetOrAddString("Marker"), default, 0);
        byte[] marker = Encoding.UTF8.GetBytes(file);
        resources.WriteInt32(marker.Length);
        resources.WriteBytes(marker);
        il.LoadConstantI4(bias!.Value);
        il.OpCode(ILOpCode.Add); // Unchecked, including at both Int32 limits.
    }
    il.OpCode(ILOpCode.Ret);
    var bodies = new BlobBuilder();
    int offset = new MethodBodyStreamEncoder(bodies).AddMethodBody(il, 2);
    metadata.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
        caller ? metadata.GetOrAddString("Run") : apply, signature, offset, MetadataTokens.ParameterHandle(1));
    var builder = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(metadata),
        bodies, managedResources: resources, deterministicIdProvider: _ => new BlobContentId(id, 0));
    var bytes = new BlobBuilder();
    builder.Serialize(bytes);
    File.WriteAllBytes(Path.Combine(output, file + ".dll"), bytes.ToArray());
}

Emit("Caller", null);
Emit("First", 11);
Emit("Second", -37);
var contexts = new[] { new AssemblyLoadContext("First", true), new AssemblyLoadContext("Second", true) };
var expected = new List<string>();
var types = new List<Type>();
foreach (var context in contexts)
{
    Assembly Load(AssemblyLoadContext owner, string directory, string file)
    {
        using var stream = File.OpenRead(Path.Combine(directory, file + ".dll"));
        var assembly = owner.LoadFromStream(stream);
        if (AssemblyLoadContext.GetLoadContext(assembly) != owner)
        {
            throw new InvalidDataException("Assembly outside requested context");
        }
        return assembly;
    }
    var impl = Load(context, output, context.Name!);
    Load(context, forwarders, "Relay");
    var facade = Load(context, forwarders, "Facade");
    var caller = Load(context, output, "Caller");
    var outer = facade.GetType("Example.Outer", true)!;
    var nested = facade.GetType("Example.Outer+Inner", true)!;
    if (outer.Assembly != impl || nested.DeclaringType != outer)
    {
        throw new InvalidDataException("Incorrect forwarded type owner");
    }
    types.Add(outer);
    using var resource = new StreamReader(impl.GetManifestResourceStream("Marker")!);
    var target = outer.GetMethod("Apply")!;
    var entry = caller.GetType("Example.Entry", true)!.GetMethod("Run")!;
    var code = entry.GetMethodBody()!.GetILAsByteArray()!;
    if (code is not [0x02, 0x28, _, _, _, 0x0a, ..])
    {
        throw new InvalidDataException("Expected a forwarded MemberRef call");
    }
    int member = BinaryPrimitives.ReadInt32LittleEndian(code.AsSpan(2));
    if (entry.Module.ResolveMethod(member) != target || target.MetadataToken != entry.MetadataToken)
    {
        throw new InvalidDataException("Expected different modules with colliding MethodDef tokens");
    }
    var signature = target.Module.ResolveSignature(target.MetadataToken);
    if (!signature.SequenceEqual(entry.Module.ResolveSignature(member)))
    {
        throw new InvalidDataException("Forwarded signature changed");
    }
    // Reloading identical bytes in another ALC creates a distinct definition
    // despite the matching MVID, name and tokens.
    var twin = new AssemblyLoadContext("Twin", true);
    try
    {
        var copy = Load(twin, output, context.Name!).GetType("Example.Outer", true)!;
        if (copy == outer || copy.AssemblyQualifiedName != outer.AssemblyQualifiedName ||
            copy.Module.ModuleVersionId != outer.Module.ModuleVersionId ||
            copy.MetadataToken != outer.MetadataToken || copy.GetMethod("Apply") == target)
        {
            throw new InvalidDataException("Identical image context isolation failed");
        }
    }
    finally
    {
        twin.Unload();
    }
    var apply = target.CreateDelegate<Func<int, int>>();
    var run = entry.CreateDelegate<Func<int, int>>();
    var mvid = Convert.ToHexStringLower(outer.Module.ModuleVersionId.ToByteArray());
    expected.Add($"{mvid} {outer.MetadataToken & 0xffffff} {nested.MetadataToken & 0xffffff} {resource.ReadToEnd()}");
    expected.Add($"{member} {target.MetadataToken} {(int)target.Attributes} " +
                 $"{(int)target.GetMethodImplementationFlags()} {Convert.ToHexStringLower(signature)}");
    foreach (int x in inputs)
    {
        expected.Add($"{x} {apply(x)} {run(x)}");
    }
}
if (types[0] == types[1] || types[0].AssemblyQualifiedName != types[1].AssemblyQualifiedName ||
    types[0].Module.ModuleVersionId == types[1].Module.ModuleVersionId)
{
    throw new InvalidDataException("Expected distinct types with matching names");
}
foreach (var context in contexts)
{
    context.Unload();
}
File.WriteAllLines(Path.Combine(output, "expected.txt"), expected);
Console.WriteLine($"Microsoft .NET {Environment.Version} 2 independent and 2 identical-image loads, " +
                  "2 resolved members, 10 direct and forwarded inputs");
