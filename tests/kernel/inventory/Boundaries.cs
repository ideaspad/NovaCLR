// Supplement the shared public/protected and opcode inventories. Read only PE metadata.
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Text;
using System.Text.Json;

if (args.Length != 3)
    throw new ArgumentException("expected reference DLL directory, implementation directory and output");
using var types = Open("types.jsonl");
using var services = Open("services.jsonl");
StreamWriter Open(string name) => new(new FileStream(Path.Combine(args[2], name),
    FileMode.CreateNew, FileAccess.Write), new UTF8Encoding(false)) { NewLine = "\n" };

foreach (var (role, directory) in new[] { ("reference", args[0]), ("implementation", args[1]) })
{
    foreach (var path in Directory.GetFiles(directory, "*.dll").Order(StringComparer.Ordinal))
    {
        using var pe = new PEReader(File.OpenRead(path));
        if (!pe.HasMetadata) continue;
        var md = pe.GetMetadataReader();
        var identity = md.GetAssemblyDefinition().GetAssemblyName();
        string assembly = identity.Name!;
        var names = new Signatures(md, assembly);
        foreach (var handle in md.TypeDefinitions)
        {
            var definition = md.GetTypeDefinition(handle);
            var type = names.Name(handle);
            bool isInterface = definition.Attributes.HasFlag(TypeAttributes.Interface);
            types.WriteLine(JsonSerializer.Serialize(new
            {
                role, assembly, type, token = MetadataTokens.GetToken(handle).ToString("X8"),
                isInterface, baseType = names.Type(definition.BaseType),
                interfaces = definition.GetInterfaceImplementations().Select(i =>
                    names.Type(md.GetInterfaceImplementation(i).Interface)),
                methods = definition.GetMethods().Count
            }));
            if (role != "implementation") continue;

            foreach (var methodHandle in definition.GetMethods())
            {
                var method = md.GetMethodDefinition(methodHandle);
                bool internalCall = method.ImplAttributes.HasFlag(MethodImplAttributes.InternalCall);
                bool pinvoke = method.Attributes.HasFlag(MethodAttributes.PinvokeImpl);
                var code = method.ImplAttributes & MethodImplAttributes.CodeTypeMask;
                if (!internalCall && !pinvoke && code == MethodImplAttributes.IL) continue;
                var import = method.GetImport();
                services.WriteLine(JsonSerializer.Serialize(new
                {
                    identity = identity.FullName, assembly, type, name = md.GetString(method.Name),
                    token = MetadataTokens.GetToken(methodHandle).ToString("X8"),
                    signature = Signatures.Method(method.DecodeSignature(names, 0)),
                    // Runtime and CodeTypeMask have the same numeric value.
                    internalCall, pinvoke, code = code == MethodImplAttributes.Runtime ? "Runtime" : code.ToString(),
                    library = pinvoke ? md.GetString(md.GetModuleReference(import.Module).Name) : "",
                    entry = pinvoke ? md.GetString(import.Name) : "",
                    execution = "NOT_RUN"
                }));
            }
        }
    }
}
