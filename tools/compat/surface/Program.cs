using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

// Inspect trusted reference images and locally built fixtures as data only.
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (args.Length != 2)
    throw new ArgumentException("Expected a DLL directory and a new JSONL file");
using var stream = new FileStream(args[1], FileMode.CreateNew, FileAccess.Write);
using var writer = new StreamWriter(stream, new UTF8Encoding(false)) { NewLine = "\n" };
var surface = new Surface(writer);
foreach (var file in Directory.GetFiles(args[0], "*.dll").Order(StringComparer.Ordinal))
    surface.Read(file);
surface.Resolve();

internal sealed class Surface(StreamWriter output)
{
    private readonly Dictionary<string, string> assemblies = new(StringComparer.OrdinalIgnoreCase);
    private readonly Dictionary<(string Assembly, string Name), bool> definitions = new();
    private readonly Dictionary<(string Assembly, string Name), string> links = new();

    private void Emit<T>(T row) => output.WriteLine(JsonSerializer.Serialize(row));
    private static string Token(EntityHandle handle) => MetadataTokens.GetToken(handle).ToString("X8");

    public void Read(string path)
    {
        byte[] image = File.ReadAllBytes(path);
        using var pe = new PEReader(new MemoryStream(image, writable: false));
        MetadataReader md = pe.GetMetadataReader();
        var identity = md.GetAssemblyDefinition().GetAssemblyName();
        string assembly = identity.Name!;
        if (assembly != Path.GetFileNameWithoutExtension(path) || !assemblies.TryAdd(assembly, identity.FullName))
            throw new InvalidDataException("Duplicate or misnamed assembly: " + assembly);
        Emit(new
        {
            kind = "assembly", assembly, identity = identity.FullName,
            version = identity.Version!.ToString(),
            publicKeyToken = Convert.ToHexStringLower(identity.GetPublicKeyToken() ?? []),
            mvid = md.GetGuid(md.GetModuleDefinition().Mvid),
            sha256 = Convert.ToHexStringLower(SHA256.HashData(image))
        });
        var names = new Signatures(md, assembly);
        string Blob(BlobHandle handle) => Convert.ToHexString(md.GetBlobBytes(handle));
        bool Public(MethodDefinitionHandle h) => !h.IsNil &&
            (md.GetMethodDefinition(h).Attributes & MethodAttributes.MemberAccessMask) == MethodAttributes.Public;
        bool Visible(TypeDefinitionHandle h)
        {
            var t = md.GetTypeDefinition(h);
            return (t.Attributes & TypeAttributes.VisibilityMask) switch
            {
                TypeAttributes.Public => !t.IsNested,
                TypeAttributes.NestedPublic => Visible(t.GetDeclaringType()),
                _ => false
            };
        }
        object[] Generics(GenericParameterHandleCollection handles) => handles.Select(h =>
        {
            var parameter = md.GetGenericParameter(h);
            return (object)new
            {
                parameter.Index, name = md.GetString(parameter.Name), flags = (int)parameter.Attributes,
                constraints = parameter.GetConstraints().Select(c =>
                    names.Type(md.GetGenericParameterConstraint(c).Type))
            };
        }).ToArray();

        foreach (var handle in md.TypeDefinitions)
        {
            var t = md.GetTypeDefinition(handle);
            string type = names.Name(handle);
            bool visible = Visible(handle);
            definitions.Add((identity.FullName, type), visible);
            if (!visible)
                continue;
            Emit(new
            {
                kind = "type", assembly, type, token = Token(handle), nested = t.IsNested,
                flags = (int)t.Attributes, baseType = names.Type(t.BaseType),
                interfaces = t.GetInterfaceImplementations().Select(i =>
                    names.Type(md.GetInterfaceImplementation(i).Interface)),
                generics = Generics(t.GetGenericParameters())
            });

            // Use MethodSemantics associations, not get_/set_ name heuristics.
            var accessors = new HashSet<MethodDefinitionHandle>();
            string[] Access(IEnumerable<MethodDefinitionHandle> handles)
            {
                var methods = handles.Where(Public).Distinct().ToArray();
                accessors.UnionWith(methods);
                return methods.Select(h => Token(h)).ToArray();
            }
            foreach (var h in t.GetProperties())
            {
                var property = md.GetPropertyDefinition(h);
                var a = property.GetAccessors();
                var methods = Access([a.Getter, a.Setter, .. a.Others]);
                if (methods.Length > 0)
                    Emit(new
                    {
                        kind = "property", assembly, type, token = Token(h), name = md.GetString(property.Name),
                        signature = Signatures.Method(property.DecodeSignature(names, 0)),
                        blob = Blob(property.Signature), methods
                    });
            }
            foreach (var h in t.GetEvents())
            {
                var ev = md.GetEventDefinition(h);
                var a = ev.GetAccessors();
                var methods = Access([a.Adder, a.Remover, a.Raiser, .. a.Others]);
                if (methods.Length > 0)
                    Emit(new
                    {
                        kind = "event", assembly, type, token = Token(h), name = md.GetString(ev.Name),
                        signature = names.Type(ev.Type), methods
                    });
            }
            foreach (var h in t.GetFields())
            {
                var field = md.GetFieldDefinition(h);
                if ((field.Attributes & FieldAttributes.FieldAccessMask) != FieldAttributes.Public)
                    continue;
                string name = md.GetString(field.Name);
                bool storage = name == "value__" && field.Attributes.HasFlag(FieldAttributes.RTSpecialName);
                Emit(new
                {
                    kind = storage ? "storage" : "field", assembly, type, token = Token(h), name,
                    flags = (int)field.Attributes, signature = field.DecodeSignature(names, 0),
                    blob = Blob(field.Signature)
                });
            }
            foreach (var h in t.GetMethods().Where(Public))
            {
                var method = md.GetMethodDefinition(h);
                string name = md.GetString(method.Name);
                string kind = accessors.Contains(h) ? "accessor" :
                    name is ".ctor" or ".cctor" ? "constructor" : "method";
                Emit(new
                {
                    kind, assembly, type, token = Token(h), name, flags = (int)method.Attributes,
                    signature = Signatures.Method(method.DecodeSignature(names, 0)),
                    blob = Blob(method.Signature), generics = Generics(method.GetGenericParameters()),
                    parameters = method.GetParameters().Select(p =>
                    {
                        var parameter = md.GetParameter(p);
                        return new { parameter.SequenceNumber, name = md.GetString(parameter.Name),
                                     flags = (int)parameter.Attributes };
                    })
                });
            }
        }

        foreach (var h in md.ExportedTypes)
        {
            var exported = md.GetExportedType(h);
            string name = md.GetString(exported.Name);
            var seen = new HashSet<ExportedTypeHandle> { h };
            while (exported.Implementation.Kind == HandleKind.ExportedType)
            {
                var parent = (ExportedTypeHandle)exported.Implementation;
                if (!seen.Add(parent))
                    throw new InvalidDataException("Cyclic nested export");
                exported = md.GetExportedType(parent);
                name = md.GetString(exported.Name) + "+" + name;
            }
            if (!exported.IsForwarder || exported.Implementation.Kind != HandleKind.AssemblyReference)
                throw new InvalidDataException("Not a single-module type forwarder: " + name);
            string type = Signatures.Qualified(md.GetString(exported.Namespace), name);
            var target = md.GetAssemblyReference((AssemblyReferenceHandle)exported.Implementation);
            links.Add((identity.FullName, type), target.GetAssemblyName().FullName);
        }
    }

    public void Resolve()
    {
        if (assemblies.Count == 0)
            throw new InvalidDataException("Empty assembly set");
        foreach (var (key, direct) in links.OrderBy(x => x.Key.Assembly, StringComparer.Ordinal)
                                         .ThenBy(x => x.Key.Name, StringComparer.Ordinal))
        {
            string target = Bind(direct);
            var seen = new HashSet<string> { key.Assembly };
            if (definitions.ContainsKey(key))
                throw new InvalidDataException("Forwarder shadows a definition");
            while (links.TryGetValue((target, key.Name), out var next))
            {
                if (!seen.Add(target))
                    throw new InvalidDataException("Cyclic forwarder: " + key.Name);
                target = Bind(next);
            }
            bool external = !assemblies.ContainsKey(new AssemblyName(target).Name!);
            bool found = definitions.TryGetValue((target, key.Name), out bool visible);
            if (!external && !found)
                throw new InvalidDataException($"Unresolved forwarder {key.Name} to {target}");
            Emit(new
            {
                kind = external ? "externalForwarder" : visible ? "forwarder" : "hiddenExport",
                assembly = new AssemblyName(key.Assembly).Name,
                type = key.Name, direct, target, nested = key.Name.Contains('+')
            });
        }
    }

    private string Bind(string reference)
    {
        // The reference facades can use version 0.0.0.0. Restrict that
        // substitution to a single same-name, same-culture, same-key target.
        var requested = new AssemblyName(reference);
        if (!assemblies.TryGetValue(requested.Name!, out string? target))
            return reference;  // Facades can refer to libraries outside Microsoft.NETCore.App.Ref.
        if (requested.Version == new Version(0, 0, 0, 0))
            requested.Version = new AssemblyName(target).Version;
        if (requested.FullName != target)
            throw new InvalidDataException($"Forwarding identity mismatch: {reference} / {target}");
        return target;
    }
}
