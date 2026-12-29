using System.Buffers.Binary;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Text.Json;

// Decode the two test PEs without executing them. Re-read the real Constant
// table from the pinned reference assemblies, independently of the oracle.
if (Environment.Version != new Version(10, 0, 14) || args.Length != 3)
    throw new InvalidDataException("expected reference directory and two input DLLs");

var fields = new Dictionary<(string, string, string), (int Token, string Signature, int Value)>();
foreach (string assembly in new[] { "System.Runtime", "Microsoft.CSharp" })
{
    using var pe = new PEReader(File.OpenRead(Path.Combine(args[0], assembly + ".dll")));
    var md = pe.GetMetadataReader();
    var names = new Signatures(md, assembly);
    string identity = md.GetAssemblyDefinition().GetAssemblyName().FullName;
    foreach (var handle in md.FieldDefinitions)
    {
        var field = md.GetFieldDefinition(handle);
        if (field.Attributes != (FieldAttributes.Public | FieldAttributes.Static |
                                 FieldAttributes.Literal | FieldAttributes.HasDefault)) continue;
        var constant = md.GetConstant(field.GetDefaultValue());
        if (constant.TypeCode is not (ConstantTypeCode.Int32 or ConstantTypeCode.Char)) continue;
        var blob = md.GetBlobReader(constant.Value);
        int value = constant.TypeCode == ConstantTypeCode.Char ? blob.ReadUInt16() : blob.ReadInt32();
        if (blob.RemainingBytes != 0) throw new InvalidDataException("invalid constant");
        fields.Add((identity, names.Name(field.GetDeclaringType()), md.GetString(field.Name)),
                   (MetadataTokens.GetToken(handle), field.DecodeSignature(names, 0), value));
    }
}

using var reflection = new PEReader(File.OpenRead(args[1]));
using var loads = new PEReader(File.OpenRead(args[2]));
var rm = reflection.GetMetadataReader();
var lm = loads.GetMetadataReader();
var namesForLoads = new Signatures(lm, "LiteralLoads");
const string Runtime = "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a";

static (string, string) Owner(MetadataReader md, EntityHandle owner)
{
    var type = md.GetTypeReference((TypeReferenceHandle)owner);
    var scope = md.GetAssemblyReference((AssemblyReferenceHandle)type.ResolutionScope);
    if (scope.Flags != 0) throw new InvalidDataException("invalid assembly flags");
    return (scope.GetAssemblyName().FullName, Signatures.Qualified(md.GetString(type.Namespace), md.GetString(type.Name)));
}

static int Token(byte[] il, int offset, int opcode)
{
    if (il[offset] != opcode) throw new InvalidDataException("unexpected opcode");
    return BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(offset + 1));
}

static MethodBodyBlock Body(PEReader pe, string module, int rid, string name)
{
    var md = pe.GetMetadataReader();
    var m = md.GetMethodDefinition(MetadataTokens.MethodDefinitionHandle(rid));
    if (md.GetString(md.GetAssemblyDefinition().Name) != module ||
        md.GetString(md.GetTypeDefinition(m.GetDeclaringType()).Name) != module ||
        md.GetString(m.Name) != name || m.Attributes != (MethodAttributes.Public | MethodAttributes.Static) ||
        !md.GetBlobBytes(m.Signature).SequenceEqual(new byte[] { 0, 1, 8, 8 }))
        throw new InvalidDataException("unexpected method");
    return pe.GetMethodBody(m.RelativeVirtualAddress);
}

void VerifyCall(byte[] il, int offset, int opcode, int rid, string type, string name, string signature)
{
    var m = rm.GetMemberReference(MetadataTokens.MemberReferenceHandle(rid));
    if (Token(il, offset, opcode) != 0x0A000000 + rid || Owner(rm, m.Parent) != (Runtime, type) ||
        rm.GetString(m.Name) != name ||
        Signatures.Method(m.DecodeMethodSignature(new Signatures(rm, "LiteralAccess"), 0)) != signature)
        throw new InvalidDataException("reflection method changed");
}

for (int i = 0; i < 46; ++i)
{
    int rid = 2 * i + 1;
    var read = Body(reflection, "LiteralAccess", rid, $"R{i:D2}");
    var il = read.GetILBytes()!;
    if (read.ExceptionRegions.Length != 0 || il.Length != 33 || !il.AsSpan(30).SequenceEqual(new byte[] { 2, 0x61, 0x2A }))
        throw new InvalidDataException("unexpected reflection flow");
    var (identity, type) = Owner(rm, MetadataTokens.EntityHandle(Token(il, 0, 0xD0)));
    VerifyCall(il, 5, 0x28, 1, "System.Type", "GetTypeFromHandle",
               "cc=00 arity=0 required=1 (valuetype [System.Runtime]System.RuntimeTypeHandle)->class [System.Runtime]System.Type");
    int operand = Token(il, 10, 0x72);
    if ((operand >> 24) != 0x70) throw new InvalidDataException("not a user string");
    string name = rm.GetUserString(MetadataTokens.UserStringHandle(operand & 0xFFFFFF));
    VerifyCall(il, 15, 0x6F, 2, "System.Type", "GetField",
               "cc=20 arity=0 required=1 (String)->class [System.Runtime]System.Reflection.FieldInfo");
    VerifyCall(il, 20, 0x6F, 3, "System.Reflection.FieldInfo", "GetRawConstantValue",
               "cc=20 arity=0 required=0 ()->Object");
    var field = fields[(identity, type, name)];
    string primitive = field.Signature == "Char" ? "System.Char" : "System.Int32";
    if (Owner(rm, MetadataTokens.EntityHandle(Token(il, 25, 0xA5))) != (Runtime, primitive))
        throw new InvalidDataException("wrong unbox type");

    var load = Body(loads, "LiteralLoads", rid, $"Load{i:D2}");
    var code = load.GetILBytes()!;
    int reference = Token(code, 0, 0x7E);
    var member = lm.GetMemberReference((MemberReferenceHandle)MetadataTokens.EntityHandle(reference));
    if (load.ExceptionRegions.Length != 0 || code.Length != 8 ||
        !code.AsSpan(5).SequenceEqual(new byte[] { 2, 0x61, 0x2A }) ||
        Owner(lm, member.Parent) != (identity, type) || lm.GetString(member.Name) != name ||
        member.DecodeFieldSignature(namesForLoads, 0) != field.Signature)
        throw new InvalidDataException("load does not reference reflected constant");
    var wrapper = Body(loads, "LiteralLoads", rid + 1, $"F{i:D2}");
    var body = wrapper.GetILBytes()!;
    var region = wrapper.ExceptionRegions.Single();
    if (body[0] != 2 || Token(body, 1, 0x28) != 0x06000000 + rid ||
        !body.AsSpan(6).SequenceEqual(Convert.FromHexString("26160ADE0526170ADE000602612A")) ||
        region.Kind != ExceptionRegionKind.Catch || region.TryOffset != 0 || region.TryLength != 11 ||
        region.HandlerOffset != 11 || region.HandlerLength != 5 ||
        Owner(lm, region.CatchType) != (Runtime, "System.MissingFieldException"))
        throw new InvalidDataException("invalid exception control");
    Console.WriteLine(JsonSerializer.Serialize(new { identity, type, name, signature = field.Signature,
        value = field.Value, token = $"{field.Token:X8}", member = $"{reference:X8}" }));
}
