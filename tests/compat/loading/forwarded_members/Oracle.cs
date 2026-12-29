using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.Loader;
using Microsoft.CodeAnalysis;
using Microsoft.CodeAnalysis.CSharp;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (args.Length != 2 || Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8)
    throw new ArgumentException("Expected .NET 10.0.14 x64, output directory and reference System.Runtime.dll");
string root = Path.GetFullPath(args[0]);
Directory.CreateDirectory(root);
var framework = MetadataReference.CreateFromFile(Path.GetFullPath(args[1]));
var rows = new List<string>();
var diagnostics = new List<string>();

byte[] Emit(string assembly, string version, string source, byte[]? dependency = null)
{
    var references = new List<MetadataReference> { framework };
    if (dependency != null) references.Add(MetadataReference.CreateFromImage(dependency));
    var tree = CSharpSyntaxTree.ParseText(
        $"[assembly:System.Reflection.AssemblyVersion(\"{version}\")]\n" + source,
        CSharpParseOptions.Default.WithLanguageVersion(LanguageVersion.CSharp14));
    var compilation = CSharpCompilation.Create(assembly, [tree], references,
        new CSharpCompilationOptions(OutputKind.DynamicallyLinkedLibrary,
            optimizationLevel: OptimizationLevel.Release, deterministic: true));
    using var stream = new MemoryStream();
    var result = compilation.Emit(stream);
    if (!result.Success) throw new InvalidDataException(string.Join(Environment.NewLine, result.Diagnostics));
    return stream.ToArray();
}

void Save(string file, byte[] bytes, int exports = 0)
{
    using var pe = new PEReader(new MemoryStream(bytes));
    var md = pe.GetMetadataReader();
    var def = md.GetAssemblyDefinition();
    var mvid = md.GetGuid(md.GetModuleDefinition().Mvid);
    if (md.ExportedTypes.Count != exports) throw new InvalidDataException(file + " export count");
    diagnostics.Add($"{file} {md.GetString(def.Name)} {def.Version} {mvid} exports={exports}");
    foreach (var item in md.ExportedTypes)
    {
        var type = md.GetExportedType(item);
        diagnostics.Add($"  {MetadataTokens.GetToken(item):X8} {md.GetString(type.Name)} " +
                        $"{MetadataTokens.GetToken(type.Implementation):X8}");
    }
    File.WriteAllBytes(Path.Combine(root, file + ".dll"), bytes);
}

const string Forward = "[assembly:System.Runtime.CompilerServices.TypeForwardedTo(typeof(Example.Outer))]";
const string Shell = "namespace Example; public static class Outer { }";
const string Client = """
    namespace Client;
    public static class Entry
    {
        public static int Run(int value) => Example.Outer.Node.Inner.Project(value) ^ 127;
        public static int Direct(int value) => Example.Outer.Project(value);
        // newarr requires the typed caller path even with an Int32 signature.
        public static int ViaArray(int value) => new[] { Example.Outer.Node.Inner.Project(value) }[0] ^ 127;
        public static int ArrayControl(int value) => new[] { Example.Outer.Project(value) }[0];
    }
    """;
string Leaf(int bias, string outer = "public", string node = "public", string inner = "public",
            string method = "public") => $$"""
    namespace Example;
    {{outer}} static class Outer
    {
        public static int Project(int value) => value - 17;
        {{node}} static class Node
        {
            {{inner}} static class Inner
            {
                public static int Project(int value, int other) => value ^ other;
                {{method}} static int Project(int value) => unchecked(value * 3 + {{bias}});
            }
        }
    }
    public static class Other
    {
        public static class Node
        {
            public static class Inner { public static int Project(int value) => ~value; }
        }
    }
    """;

foreach (var (suffix, version, bias) in new[] { ("V2", "1.0.0.2", 31), ("V10", "1.0.0.10", -73) })
{
    // The old public contract and the actual forwarder have the same assembly identity.
    // Compiling against a pre-move contract preserves TypeRef -> TypeRef -> AssemblyRef.
    var implementation = Emit("Leaf", version, Leaf(bias));
    var contract = Emit("Facade", version, Leaf(0));
    var relayContract = Emit("Relay", version, Leaf(0));
    Save("Leaf" + suffix, implementation);
    Save("Client" + suffix, Emit("Client" + suffix, "1.0.0.0", Client, contract));
    Save("Relay" + suffix, Emit("Relay", version, Forward, implementation), 3);
    Save("Facade" + suffix, Emit("Facade", version, Forward, relayContract), 3);
    Save("ThinRelay" + suffix, Emit("Relay", version, Forward, Emit("Leaf", version, Shell)), 1);
    Save("ThinFacade" + suffix, Emit("Facade", version, Forward, Emit("Relay", version, Shell)), 1);
}
Save("HiddenOuter", Emit("Leaf", "1.0.0.2", Leaf(999, outer: "internal")));
Save("HiddenMiddle", Emit("Leaf", "1.0.0.2", Leaf(999, node: "internal")));
Save("HiddenInner", Emit("Leaf", "1.0.0.2", Leaf(999, inner: "internal")));
Save("HiddenMethod", Emit("Leaf", "1.0.0.2", Leaf(999, method: "private")));
Save("Initialized", Emit("Leaf", "1.0.0.2", Leaf(999).Replace(
    "public static int Project(int value, int other)",
    "static Inner() { } public static int Project(int value, int other)", StringComparison.Ordinal)));
Save("Missing", Emit("Leaf", "1.0.0.2", Shell +
    " public static class Other { public static class Node { public static class Inner { } } }"));
Save("Cycle", Emit("Leaf", "1.0.0.2", Forward, Emit("Facade", "1.0.0.2", Shell)), 1);
File.WriteAllLines(Path.Combine(root, "metadata.txt"), diagnostics);

var cases = new[] {
    ("Complete", "ClientV2", "FacadeV2", "RelayV2", "LeafV2"),
    ("OuterOnly", "ClientV2", "ThinFacadeV2", "ThinRelayV2", "LeafV2"),
    ("SparseMiddle", "ClientV2", "FacadeV2", "ThinRelayV2", "LeafV2"),
    ("SparseEntry", "ClientV2", "ThinFacadeV2", "RelayV2", "LeafV2"),
    ("ExactHigh", "ClientV10", "FacadeV10", "RelayV10", "LeafV10"),
    ("HigherTarget", "ClientV2", "FacadeV2", "RelayV2", "LeafV10"),
    ("HigherRelay", "ClientV2", "FacadeV2", "RelayV10", "LeafV10"),
    ("HigherFacade", "ClientV2", "FacadeV10", "RelayV10", "LeafV10"),
};
foreach (var (label, caller, facade, relay, leaf) in cases)
{
    var context = new AssemblyLoadContext(label, isCollectible: true);
    Assembly Load(string file)
    {
        using var stream = File.OpenRead(Path.Combine(root, file + ".dll"));
        return context.LoadFromStream(stream);
    }
    var destination = Load(leaf);
    var hop = Load(relay);
    var source = Load(facade);
    var client = Load(caller);
    const string typeName = "Example.Outer+Node+Inner";
    var nested = destination.GetType(typeName, throwOnError: true)!;
    if (source.GetType(typeName, true) != nested || hop.GetType(typeName, true) != nested)
        throw new InvalidDataException("Wrong forwarded type " + label);
    var target = nested.GetMethod("Project", [typeof(int)])!;
    var entry = client.GetType("Client.Entry", true)!;
    var run = entry.GetMethod("Run")!;
    var direct = entry.GetMethod("Direct")!;
    byte[] il = run.GetMethodBody()!.GetILAsByteArray()!;
    int site = Array.IndexOf(il, (byte)0x28);
    if (site < 0 || site + 5 > il.Length) throw new InvalidDataException("Missing call instruction " + label);
    int member = BitConverter.ToInt32(il, site + 1);
    if (member >> 24 != 10)
        throw new InvalidDataException("Missing MemberRef " + label);
    if (label is "OuterOnly" or "SparseMiddle" or "SparseEntry")
    {
        // Reflection resolves the outer type and then its nested definitions.
        // A TypeRef path also requires each nested export at each hop.
        try
        {
            _ = run.Module.ResolveMethod(member);
            throw new InvalidDataException("Bound a missing nested export " + label);
        }
        catch (TypeLoadException) { }
        try
        {
            _ = run.Invoke(null, [13]);
            throw new InvalidDataException("Called a missing nested export " + label);
        }
        catch (TargetInvocationException error) when (error.InnerException is TypeLoadException)
        {
            Console.WriteLine($"REJECT {label} TypeLoadException after successful GetType");
        }
        context.Unload();
        continue;
    }
    if (run.Module.ResolveMethod(member) != target)
        throw new InvalidDataException("Wrong method identity " + label);
    foreach (int value in new[] { int.MinValue, -17, 0, 43, int.MaxValue })
    {
        object? expected = run.Invoke(null, [value]);
        object? control = direct.Invoke(null, [value]);
        if (!Equals(entry.GetMethod("ViaArray")!.Invoke(null, [value]), expected) ||
            !Equals(entry.GetMethod("ArrayControl")!.Invoke(null, [value]), control))
            throw new InvalidDataException("Typed wrapper mismatch " + label);
        rows.Add($"{label} {caller} {facade} {relay} {leaf} {member:X8} {nested.MetadataToken:X8} " +
                 $"{target.MetadataToken:X8} {Convert.ToHexString(target.Module.ModuleVersionId.ToByteArray())} " +
                 $"{run.MetadataToken:X8} {site} " +
                 $"{value} {expected} {control}");
    }
    context.Unload();
}

foreach (string leaf in new[] { "HiddenOuter", "HiddenMiddle", "HiddenInner", "HiddenMethod", "Missing" })
{
    var context = new AssemblyLoadContext(leaf, isCollectible: true);
    foreach (string name in new[] { leaf, "RelayV2", "FacadeV2", "ClientV2" })
    {
        using var stream = File.OpenRead(Path.Combine(root, name + ".dll"));
        Assembly loaded = context.LoadFromStream(stream);
        if (name != "ClientV2") continue;
        try
        {
            loaded.GetType("Client.Entry", true)!.GetMethod("Run")!.Invoke(null, [13]);
            throw new InvalidDataException("Inaccessible member executed " + leaf);
        }
        catch (TargetInvocationException error) when
            (leaf == "Missing" ? error.InnerException is TypeLoadException
                               : error.InnerException is MethodAccessException)
        {
            Console.WriteLine($"REJECT {leaf} {error.InnerException.GetType().Name}");
        }
    }
    context.Unload();
}
File.WriteAllLines(Path.Combine(root, "expected.txt"), rows);
Console.WriteLine($"PASS .NET {Environment.Version}: {cases.Length} forwarder chains, {rows.Count} calls");

// Independently enumerate the pinned runtime's nested exports, including
// children of generic definitions. Keep definition tokens local to each PE.
var runtime = Assembly.Load("System.Runtime");
var bcl = new List<string> { Path.GetDirectoryName(runtime.Location)! };
using (var input = File.OpenRead(runtime.Location))
using (var pe = new PEReader(input))
{
    var metadata = pe.GetMetadataReader();
    string ExportName(ExportedTypeHandle handle)
    {
        var exported = metadata.GetExportedType(handle);
        string name = metadata.GetString(exported.Name);
        if (exported.Implementation.Kind == HandleKind.ExportedType)
            return ExportName((ExportedTypeHandle)exported.Implementation) + "+" + name;
        string ns = metadata.GetString(exported.Namespace);
        return string.IsNullOrEmpty(ns) ? name : ns + "." + name;
    }
    foreach (var handle in metadata.ExportedTypes)
    {
        var exported = metadata.GetExportedType(handle);
        if (exported.Implementation.Kind != HandleKind.ExportedType) continue;
        string name = ExportName(handle);
        var definition = runtime.GetType(name, true)!;
        if (definition.FullName != name || definition.DeclaringType == null ||
            definition.Assembly == runtime || definition.MetadataToken >> 24 != 2)
            throw new InvalidDataException("Wrong nested export " + name);
        bcl.Add($"{name} {definition.Assembly.GetName().Name} {definition.MetadataToken:X8} " +
                Convert.ToHexString(definition.Module.ModuleVersionId.ToByteArray()));
    }
}
if (bcl.Count != 39) throw new InvalidDataException("Wrong runtime nested export count");
File.WriteAllLines(Path.Combine(root, "bcl.txt"), bcl);
Console.WriteLine($"PASS {bcl.Count - 1} System.Runtime nested exports");
