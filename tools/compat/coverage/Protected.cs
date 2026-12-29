using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

// Strict addition to TASK-013. Do not add inherited copies, assembly-only or
// private protected declarations. Preserve public members on a protected path.
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (args.Length is not (2 or 3 or 4))
    throw new ArgumentException("Expected a reference directory, output path and optional field and accessor paths");
using var semantics = args.Length == 4 ? new StreamWriter(
    new FileStream(args[3], FileMode.CreateNew, FileAccess.Write), new UTF8Encoding(false)) { NewLine = "\n" } : null;
using var fields = args.Length >= 3 ? new StreamWriter(
    new FileStream(args[2], FileMode.CreateNew, FileAccess.Write), new UTF8Encoding(false)) { NewLine = "\n" } : null;
using var stream = new FileStream(args[1], FileMode.CreateNew, FileAccess.Write);
using var writer = new StreamWriter(stream, new UTF8Encoding(false)) { NewLine = "\n" };
foreach (var file in Directory.GetFiles(args[0], "*.dll").Order(StringComparer.Ordinal))
{
    byte[] image = File.ReadAllBytes(file);
    using var pe = new PEReader(new MemoryStream(image, writable: false));
    MetadataReader md = pe.GetMetadataReader();
    var identity = md.GetAssemblyDefinition().GetAssemblyName();
    string assembly = identity.Name!;
    var names = new Signatures(md, assembly);
    writer.WriteLine(JsonSerializer.Serialize(new
    {
        kind = "assembly", assembly, identity = identity.FullName,
        sha256 = Convert.ToHexStringLower(SHA256.HashData(image))
    }));

    // A nested public declaration does not lift an inaccessible outer class.
    Access PathAccess(TypeDefinitionHandle handle)
    {
        var t = md.GetTypeDefinition(handle);
        Access own = (t.Attributes & TypeAttributes.VisibilityMask) switch
        {
            TypeAttributes.Public or TypeAttributes.NestedPublic => Access.Public,
            TypeAttributes.NestedFamily => Access.Family,
            TypeAttributes.NestedFamORAssem => Access.FamORAssem,
            _ => Access.Hidden
        };
        if (!t.IsNested || own == Access.Hidden)
            return own;
        Access parent = PathAccess(t.GetDeclaringType());
        if (parent == Access.Hidden || parent == Access.Public)
            return parent == Access.Hidden ? Access.Hidden : own;
        return own == Access.Public ? Access.PublicOnProtected : own;
    }

    Access MethodAccess(MethodDefinitionHandle handle) => handle.IsNil ? Access.Hidden :
        (md.GetMethodDefinition(handle).Attributes & MethodAttributes.MemberAccessMask) switch
        {
            MethodAttributes.Public => Access.Public,
            MethodAttributes.Family => Access.Family,
            MethodAttributes.FamORAssem => Access.FamORAssem,
            _ => Access.Hidden
        };

    foreach (var handle in md.TypeDefinitions)
    {
        Access path = PathAccess(handle);
        if (path == Access.Hidden)
            continue;
        var t = md.GetTypeDefinition(handle);
        string type = names.Name(handle);
        void Emit(string kind, EntityHandle h, Access access, string name, string signature)
        {
            if (access == Access.Public && path != Access.Public)
                access = Access.PublicOnProtected;
            if (access is Access.Public or Access.Hidden)
                return;
            if (kind == "field" && fields != null)
            {
                var field = md.GetFieldDefinition((FieldDefinitionHandle)h);
                fields.WriteLine(JsonSerializer.Serialize(new
                {
                    assembly, identity = identity.FullName, type, name, signature, visibility = access.ToString(),
                    path = path.ToString(), token = MetadataTokens.GetToken(h).ToString("X8"),
                    flags = (int)field.Attributes
                }));
            }
            writer.WriteLine(JsonSerializer.Serialize(new
            {
                assembly, type, kind, name, signature, visibility = access.ToString(),
                path = path.ToString(), token = MetadataTokens.GetToken(h).ToString("X8")
            }));
        }
        Emit("type", handle, path, md.GetString(t.Name), "");
        var associated = new Dictionary<MethodDefinitionHandle, string>();
        Access Associate(EntityHandle owner, params MethodDefinitionHandle[] methods)
        {
            var visible = methods.Where(m => MethodAccess(m) != Access.Hidden).ToArray();
            var access = visible.Select(MethodAccess).DefaultIfEmpty(Access.Hidden).Max();
            foreach (var m in visible)
                associated.Add(m, access == Access.Public && path == Access.Public
                    ? "accessorOnPublic" : "accessor");
            if (access != Access.Hidden && !(access == Access.Public && path == Access.Public))
                foreach (var method in visible)
                    semantics?.WriteLine($"{assembly}\t{MetadataTokens.GetToken(owner):X8}\t{MetadataTokens.GetToken(method):X8}");
            return access;
        }
        foreach (var h in t.GetProperties())
        {
            var p = md.GetPropertyDefinition(h);
            var a = p.GetAccessors();
            Emit("property", h, Associate(h, [a.Getter, a.Setter, .. a.Others]),
                 md.GetString(p.Name), Signatures.Method(p.DecodeSignature(names, 0)));
        }
        foreach (var h in t.GetEvents())
        {
            var e = md.GetEventDefinition(h);
            var a = e.GetAccessors();
            Emit("event", h, Associate(h, [a.Adder, a.Remover, a.Raiser, .. a.Others]),
                 md.GetString(e.Name), names.Type(e.Type));
        }
        foreach (var h in t.GetFields())
        {
            var f = md.GetFieldDefinition(h);
            Access access = (f.Attributes & FieldAttributes.FieldAccessMask) switch
            {
                FieldAttributes.Public => Access.Public,
                FieldAttributes.Family => Access.Family,
                FieldAttributes.FamORAssem => Access.FamORAssem,
                _ => Access.Hidden
            };
            string name = md.GetString(f.Name);
            bool storage = name == "value__" && f.Attributes.HasFlag(FieldAttributes.RTSpecialName);
            Emit(storage ? "storage" : "field", h, access, name, f.DecodeSignature(names, 0));
        }
        foreach (var h in t.GetMethods())
        {
            Access access = MethodAccess(h);
            if (access == Access.Hidden || (path == Access.Public && access == Access.Public))
                continue;
            var m = md.GetMethodDefinition(h);
            string name = md.GetString(m.Name);
            string kind = associated.TryGetValue(h, out var value) ? value :
                          name is ".ctor" or ".cctor" ? "constructor" : "method";
            Emit(kind, h, access, name, Signatures.Method(m.DecodeSignature(names, 0)));
        }
    }
}

// Order selects the most accessible property/event accessor.
internal enum Access { Hidden, Family, FamORAssem, Public, PublicOnProtected }
