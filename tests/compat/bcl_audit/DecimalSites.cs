// Read the locked caller and CoreLib as PE data. Do not load or invoke either DLL.
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Text.Json;

string Token(EntityHandle h) => MetadataTokens.GetToken(h).ToString("X8");
void Read(string path, bool entry)
{
    using var pe = new PEReader(File.OpenRead(path));
    var md = pe.GetMetadataReader();
    string Hex(BlobHandle h) => Convert.ToHexString(md.GetBlobBytes(h));
    string TypeName(TypeDefinitionHandle h)
    {
        var t = md.GetTypeDefinition(h);
        var outer = t.GetDeclaringType();
        var prefix = !outer.IsNil ? TypeName(outer) + "+" :
                     t.Namespace.IsNil ? "" : md.GetString(t.Namespace) + ".";
        return prefix + md.GetString(t.Name);
    }
    var wanted = args.Skip(2).ToHashSet();
    foreach (var h in md.MethodDefinitions)
    {
        if (!entry && !wanted.Contains(Token(h))) continue;
        var m = md.GetMethodDefinition(h);
        var type = TypeName(m.GetDeclaringType());
        if (entry && (type != "Entry" || Hex(m.Signature) != "00010808" ||
            (m.Attributes & MethodAttributes.MemberAccessMask) != MethodAttributes.Public)) continue;
        var body = pe.GetMethodBody(m.RelativeVirtualAddress);
        Console.WriteLine(JsonSerializer.Serialize(new { kind = entry ? "entry" : "core", token = Token(h),
            name = type + "::" + md.GetString(m.Name), signature = Hex(m.Signature),
            il = Convert.ToHexString(body.GetILBytes()!), handlers = body.ExceptionRegions.Length }));
    }
    if (entry) return;
    foreach (var i in new[]{0x178, 0x17b, 0xaf, 0x4b3, 0x1bf})
    {
        var h = MetadataTokens.MethodSpecificationHandle(i);
        var spec = md.GetMethodSpecification(h);
        Console.WriteLine(JsonSerializer.Serialize(new {kind = "spec", token = Token(h),
            method = Token(spec.Method), arguments = Hex(spec.Signature)}));
    }
    var getter = md.GetMemberReference(MetadataTokens.MemberReferenceHandle(0xff));
    var receiver = md.GetTypeSpecification((TypeSpecificationHandle)getter.Parent);
    var field = md.GetFieldDefinition(MetadataTokens.FieldDefinitionHandle(0x25b1));
    var rva = field.GetRelativeVirtualAddress();
    Console.WriteLine(JsonSerializer.Serialize(new {kind = "data", token = "0A0000FF",
        name = md.GetString(getter.Name), signature = Hex(getter.Signature),
        receiver = Hex(receiver.Signature), fieldRva = rva,
        table = Convert.ToHexString(pe.GetSectionData(rva).GetContent(0, 40).ToArray())}));
}

Read(args[0], true);
Read(args[1], false);

