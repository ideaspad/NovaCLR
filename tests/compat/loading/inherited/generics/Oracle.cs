using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.Loader;
using System.Security;

if (args.Length != 1 || Environment.Version.Major != 10)
    throw new ArgumentException("Expected .NET 10 and a project tree.");
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
string PathFor(string project, string name) =>
    Path.Combine(args[0], project, "bin", "Release", "net10.0", name + ".dll");
string Identity(string project, string name) => AssemblyName.GetAssemblyName(PathFor(project, name)).FullName;
if (Identity("Target", "ChainTarget") != Identity("Contract", "ChainTarget") ||
    Identity("Strict", "ChainMiddle") != Identity("Middle", "ChainMiddle"))
    throw new InvalidDataException("Assembly identity changed during substitution.");

// Inspect the encoded search root even when the CLR refuses to construct it.
static string Parent(MetadataReader metadata, EntityHandle handle)
{
    if (handle.Kind == HandleKind.TypeSpecification)
    {
        var spec = metadata.GetTypeSpecification((TypeSpecificationHandle)handle);
        var blob = metadata.GetBlobReader(spec.Signature);
        if (blob.ReadByte() != 0x15 || blob.ReadByte() != 0x12)
            throw new InvalidDataException("Expected a constructed class.");
        handle = blob.ReadTypeHandle();
    }
    return metadata.GetString(metadata.GetTypeReference((TypeReferenceHandle)handle).Name);
}

static int Operand(byte[] il, int offset)
{
    if (offset < 0 || il[offset] != 0x28) throw new InvalidDataException("Expected call.");
    return BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(offset + 1));
}

static string Outcome(Action action)
{
    try { action(); return "ok"; }
    catch (TypeLoadException) { return "type"; }
    catch (VerificationException) { return "method"; }
}

var cases = new (string Wrapper, string Start)[]
{
    ("FixedEcho", "Fixed"), ("FixedPair", "Fixed"),
    ("Reordered", "Projected`2"), ("ReorderedPair", "Projected`2"), ("Nearest", "Projected`2"),
    ("ErasedStep", "Erased`1"), ("ErasedMethod", "Erased`1"),
    ("NamedStep", "Erased`1"), ("NamedMethod", "Erased`1"),
    ("OwnerConstraint", "Restricted`1"), ("MethodConstraint", "Erased`1"),
    ("Composite", "Projected`2"), ("Neighbor", "Stable"), ("Control", "Direct")
};

using var pe = new PEReader(File.OpenRead(PathFor("Caller", "ChainCaller")));
var metadata = pe.GetMetadataReader();
foreach (string middle in new[] { "Middle", "Strict" })
{
    var context = new AssemblyLoadContext(middle, isCollectible: true);
    Assembly Load(string project, string name)
    {
        using var stream = File.OpenRead(PathFor(project, name));
        return context.LoadFromStream(stream);
    }

    var neighbor = Load("Neighbor", "Neighbor");
    var bridge = Load(middle, "ChainMiddle");
    var target = Load("Target", "ChainTarget");
    var caller = Load("Caller", "ChainCaller");
    var entry = caller.GetType("GenericEntry", true)!;
    Func<int, int>? retry = null;
    if (middle == "Middle")
    {
        retry = entry.GetMethod("ErasedStep")!.CreateDelegate<Func<int, int>>();
        try
        {
            retry(17);
            throw new InvalidDataException("The missing ChainBase was supplied by another image.");
        }
        catch (FileNotFoundException) { }
    }
    var implementation = Load("Base", "ChainBase");
    var root = implementation.GetType("Chain.Root`1", true)!.MakeGenericType(typeof(int));
    var stable = implementation.GetType("Chain.Stable", true)!;
    var decoy = neighbor.GetType("Chain.Stable", true)!;
    var step = stable.GetMethod("Step")!;
    if (stable.MetadataToken != decoy.MetadataToken || step.MetadataToken != decoy.GetMethod("Step")!.MetadataToken ||
        implementation.ManifestModule.ModuleVersionId == neighbor.ManifestModule.ModuleVersionId)
        throw new InvalidDataException("Expected equal RIDs and distinct modules.");
    if (retry != null)
    {
        int result = retry(17);
        if (result != step.CreateDelegate<Func<int, int>>()(17) ||
            result == decoy.GetMethod("Step")!.CreateDelegate<Func<int, int>>()(17))
            throw new InvalidDataException("The original delegate selected the wrong base.");
        Console.WriteLine($"Missing ChainBase: FileNotFoundException, same delegate recovered with {result}");
    }

    var rows = new List<string>();
    foreach (var (wrapper, start) in cases)
    {
        var method = entry.GetMethod(wrapper)!;
        var il = method.GetMethodBody()!.GetILAsByteArray()!;
        bool composite = wrapper == "Composite";
        int offset = composite ? 2 : il.Length - 6;
        int token = Operand(il, offset);
        if (composite)
        {
            var inner = entry.GetMethod("Inner", BindingFlags.NonPublic | BindingFlags.Static)!;
            foreach (var (position, argument) in new[] { (2, typeof(int)), (9, typeof(uint)) })
            {
                var local = caller.ManifestModule.ResolveMethod(Operand(il, position))!;
                if (local.MetadataToken != inner.MetadataToken || local.GetGenericArguments().Single() != argument)
                    throw new InvalidDataException("Expected the two local Inner<T> calls.");
            }
            var nested = inner.GetMethodBody()!.GetILAsByteArray()!;
            token = Operand(nested, nested.Length - 6);
        }
        var handle = MetadataTokens.EntityHandle(token);
        if (handle.Kind == HandleKind.MethodSpecification)
            handle = metadata.GetMethodSpecification((MethodSpecificationHandle)handle).Method;
        var member = metadata.GetMemberReference((MemberReferenceHandle)handle);
        if (Parent(metadata, member.Parent) != start)
            throw new InvalidDataException($"Wrong MemberRef parent for {wrapper}.");

        MethodBase? bound = null;
        string resolution = Outcome(() =>
        {
            bound = caller.ManifestModule.ResolveMethod(token, null, composite ? [typeof(int)] : null)!;
            Type owner = wrapper switch
            {
                "Neighbor" => decoy,
                "Control" => target.GetType("Chain.Direct", true)!,
                "Nearest" => bridge.GetType("Chain.Mid`2", true)!.MakeGenericType(typeof(int), typeof(uint)),
                _ when start == "Erased`1" => stable,
                _ => root
            };
            if (bound.DeclaringType != owner) throw new InvalidDataException($"Wrong owner of {wrapper}.");
            if (composite)
            {
                var other = caller.ManifestModule.ResolveMethod(token, null, [typeof(uint)])!;
                if (other.DeclaringType != root || other.MetadataToken != bound.MetadataToken ||
                    bound.GetGenericArguments().Single() != typeof(int) ||
                    other.GetGenericArguments().Single() != typeof(uint))
                    throw new InvalidDataException("Wrong generic projection from Inner<T>.");
            }
        });

        var expected = middle == "Strict" && wrapper is not ("Neighbor" or "Control") ? "type" :
                       wrapper == "OwnerConstraint" ? "type" : wrapper == "MethodConstraint" ? "method" : "ok";
        if (resolution != expected) throw new InvalidDataException($"{middle} {wrapper}: {resolution}");
        string id = bound == null ? "-" : Convert.ToHexString(bound.Module.ModuleVersionId.ToByteArray());
        var type = (bound?.DeclaringType?.MetadataToken ?? 0) & 0xffffff;
        rows.Add($"{wrapper} {method.MetadataToken} {offset} {MetadataTokens.GetToken(handle)} " +
                 $"{id} {type} {bound?.MetadataToken ?? 0} {resolution}");
        var invoke = method.CreateDelegate<Func<int, int>>();
        foreach (int input in new[] { 17, -3, 0, int.MinValue, int.MaxValue })
        {
            int value = 0;
            var result = Outcome(() => value = invoke(input));
            if (result != resolution)
                throw new InvalidDataException($"{middle} {wrapper} resolved as {resolution} but ran as {result}");
            rows.Add($"{input} {value}");
        }
        Console.WriteLine($"{middle} {wrapper}: {start} -> {bound?.DeclaringType} {resolution}");
    }
    File.WriteAllLines(Path.Combine(args[0], middle + ".txt"), rows);
    Console.WriteLine($"Microsoft .NET {Environment.Version}: {middle}, {cases.Length} paths, {rows.Count - cases.Length} calls");
    context.Unload();
}
