using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.Loader;

// The CLR resolves the positive fixtures independently. The malformed
// fixtures are data for NovaCLR only and are never loaded into the runtime.
string output = Path.GetFullPath(args.Single());
Directory.CreateDirectory(output);
Version version = new(1, 2, 3, 4);
Assembly core = typeof(object).Assembly;
Assembly runtime = Assembly.Load("System.Runtime");
var expectations = new List<string>();
const TypeAttributes forwarder = (TypeAttributes)0x00200000;

void Emit(string module, string? destination, bool nested = false, bool duplicate = false,
          bool malformed = false, byte[]? token = null, Version? targetVersion = null,
          string? targetCulture = null)
{
    var md = new MetadataBuilder();
    var id = System.Security.Cryptography.SHA256.HashData(System.Text.Encoding.UTF8.GetBytes(module))[..16];
    md.AddModule(0, md.GetOrAddString(module + ".dll"), md.GetOrAddGuid(new Guid(id)), default, default);
    md.AddAssembly(md.GetOrAddString(module), version, default, default, 0, AssemblyHashAlgorithm.None);
    var firstField = MetadataTokens.FieldDefinitionHandle(1);
    var firstMethod = MetadataTokens.MethodDefinitionHandle(1);
    md.AddTypeDefinition(0, default, md.GetOrAddString("<Module>"), default, firstField, firstMethod);
    var ns = md.GetOrAddString("Example");
    var name = md.GetOrAddString("Outer");
    var inner = md.GetOrAddString("Inner");
    if (destination == null)
    {
        var system = runtime.GetName();
        var scope = md.AddAssemblyReference(md.GetOrAddString(system.Name!), system.Version!,
            default, md.GetOrAddBlob(system.GetPublicKeyToken()!), 0, default);
        var parent = md.AddTypeReference(scope, md.GetOrAddString("System"), md.GetOrAddString("Object"));
        var outer = md.AddTypeDefinition(TypeAttributes.Public, ns, name, parent, firstField, firstMethod);
        var child = md.AddTypeDefinition(TypeAttributes.NestedPublic, default, inner, parent, firstField, firstMethod);
        md.AddNestedType(child, outer);
    }
    else
    {
        var target = md.AddAssemblyReference(md.GetOrAddString(destination), targetVersion ?? version,
            targetCulture == null ? default : md.GetOrAddString(targetCulture),
            token == null ? default : md.GetOrAddBlob(token), 0, default);
        var outer = md.AddExportedType(malformed ? 0 : forwarder, ns, name, target, 0);
        if (nested)
        {
            md.AddExportedType(0, default, inner, outer, 0);
        }
        if (duplicate)
        {
            md.AddExportedType(forwarder, ns, name, target, 0);
        }
    }
    var builder = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(),
        new MetadataRootBuilder(md), new BlobBuilder(), deterministicIdProvider:
        _ => new BlobContentId(new Guid(id), 0));
    var bytes = new BlobBuilder();
    builder.Serialize(bytes);
    File.WriteAllBytes(Path.Combine(output, module + ".dll"), bytes.ToArray());
}

void Expect(Assembly source, string name)
{
    Type type = source.GetType(name, throwOnError: true)!;
    var target = type.Assembly.GetName();
    var key = target.GetPublicKey();
    var fullKey = key == null || key.Length == 0 ? "null" : Convert.ToHexStringLower(key);
    string culture = string.IsNullOrEmpty(target.CultureName) ? "neutral" : target.CultureName;
    using var stream = File.OpenRead(type.Assembly.Location);
    using var pe = new PEReader(stream);
    // GetName() can set the public key bit even for an empty key.
    uint flags = (uint)pe.GetMetadataReader().GetAssemblyDefinition().Flags;
    string identity = $"{target.Name}, Version={target.Version}, Culture={culture}, PublicKey={fullKey}, Flags={flags}";
    expectations.Add(string.Join('\t', source.GetName().Name, name, target.Name,
        type.MetadataToken & 0x00ffffff, identity));
}

Emit("Impl", null);
Emit("Relay", "Impl", nested: true);
Emit("Facade", "Relay", nested: true);
Emit("CycleA", "CycleB");
Emit("CycleB", "CycleA");
Emit("Ambiguous", "Impl", duplicate: true);
Emit("Malformed", "Impl", malformed: true);
Emit("BadToken", "Impl", token: [1, 2, 3]);
Emit("WrongKey", "Impl", token: [1, 2, 3, 4, 5, 6, 7, 8]);
Emit("WrongVersion", "Impl", targetVersion: new Version(1, 2, 3, 5));
Emit("WrongCulture", "Impl", targetCulture: "fr");

var context = new AssemblyLoadContext("Forwarders", isCollectible: true);
foreach (string module in new[] { "Impl", "Relay", "Facade" })
{
    var assembly = context.LoadFromAssemblyPath(Path.Combine(output, module + ".dll"));
    Expect(assembly, "Example.Outer");
    Expect(assembly, "Example.Outer+Inner");
}
context.Unload();
foreach (var assembly in new[] { runtime, core })
{
    File.Copy(assembly.Location, Path.Combine(output, assembly.GetName().Name + ".dll"), true);
}
Expect(runtime, "System.String");
Expect(runtime, "System.Int32");
Expect(runtime, "System.Nullable`1");
File.WriteAllLines(Path.Combine(output, "oracle.tsv"), expectations);
Console.WriteLine($"Microsoft .NET {Environment.Version} forwarders: {expectations.Count}");
