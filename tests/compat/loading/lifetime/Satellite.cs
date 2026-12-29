using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Resources;
using System.Runtime.Loader;

if (Environment.Version.Major != 10 || args.Length != 1)
    throw new ArgumentException("Expected .NET 10 and one output directory.");

// Keep the satellite resource-only and give it a platform dependency that
// the neutral assembly does not have. The SDK supplies the exact token.
var metadata = new MetadataBuilder();
var id = new Guid("217cee37-7f3d-4427-ba9f-f00ef1dc38ed");
metadata.AddModule(0, metadata.GetOrAddString("LoopA.resources.dll"), metadata.GetOrAddGuid(id),
    default, default);
metadata.AddAssembly(metadata.GetOrAddString("LoopA.resources"), new Version(1, 0, 0, 0),
    metadata.GetOrAddString("fr"), default, 0, AssemblyHashAlgorithm.None);
metadata.AddTypeDefinition(0, default, metadata.GetOrAddString("<Module>"), default,
    MetadataTokens.FieldDefinitionHandle(1), MetadataTokens.MethodDefinitionHandle(1));
var console = typeof(Console).Assembly.GetName();
metadata.AddAssemblyReference(metadata.GetOrAddString(console.Name!), console.Version!,
    default, metadata.GetOrAddBlob(console.GetPublicKeyToken()!), 0, default);

const string name = "Messages.fr.resources";
const string title = "fr-console";
using var memory = new MemoryStream();
using (var writer = new ResourceWriter(memory))
    writer.AddResource("Title", title);
var content = memory.ToArray();
var resources = new BlobBuilder();
resources.WriteInt32(content.Length);
resources.WriteBytes(content);
metadata.AddManifestResource(ManifestResourceAttributes.Public, metadata.GetOrAddString(name), default, 0);
var module = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(metadata),
    new BlobBuilder(), managedResources: resources, deterministicIdProvider: _ => new BlobContentId(id, 0));
var image = new BlobBuilder();
module.Serialize(image);
var bytes = image.ToArray();
var context = new AssemblyLoadContext("Satellite", isCollectible: true);
var assembly = context.LoadFromStream(new MemoryStream(bytes));
using var reader = new ResourceSet(assembly.GetManifestResourceStream(name)!);
if (assembly.GetReferencedAssemblies().Single().FullName != console.FullName || reader.GetString("Title") != title)
    throw new InvalidDataException("Incorrect satellite dependency or payload.");
context.Unload();
Directory.CreateDirectory(args[0]);
File.WriteAllBytes(Path.Combine(args[0], "LoopA.resources.dll"), bytes);
File.WriteAllBytes(Path.Combine(args[0], "messages.bin"), content);
Console.WriteLine($"Microsoft .NET {Environment.Version}: {console.FullName}, {title}");
