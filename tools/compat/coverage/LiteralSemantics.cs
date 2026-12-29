using System.Buffers.Binary;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

// Inspect the supplied assemblies as data. Resolve every TypeRef used by
// each field probe independently of the generator and its tabular output.
if (args.Length != 2 || Environment.Version != new Version(10, 0, 14))
    throw new InvalidDataException("expected LiteralInfo.dll and Inline.dll");

const string Runtime = "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a";
using var info = new PEReader(File.OpenRead(args[0]));
var md = info.GetMetadataReader();
var names = new Signatures(md, "LiteralInfo");
using var inline = new PEReader(File.OpenRead(args[1]));
if (md.MethodDefinitions.Count != 278 || inline.GetMetadataReader().MethodDefinitions.Count != 5577)
    throw new InvalidDataException("method counts changed");

(string, string) TypeName(EntityHandle handle)
{
    var type = md.GetTypeReference((TypeReferenceHandle)handle);
    var scope = md.GetAssemblyReference((AssemblyReferenceHandle)type.ResolutionScope);
    if (scope.Flags != 0) throw new InvalidDataException("invalid reference flags");
    return (scope.GetAssemblyName().FullName, Signatures.Qualified(md.GetString(type.Namespace), md.GetString(type.Name)));
}

static byte[] Read(PEReader pe, string module, string owner, int rid, string name)
{
    var reader = pe.GetMetadataReader();
    var method = reader.GetMethodDefinition(MetadataTokens.MethodDefinitionHandle(rid));
    var body = pe.GetMethodBody(method.RelativeVirtualAddress);
    if (reader.GetString(reader.GetAssemblyDefinition().Name) != module ||
        reader.GetString(reader.GetTypeDefinition(method.GetDeclaringType()).Name) != owner ||
        reader.GetString(method.Name) != name || !body.ExceptionRegions.IsEmpty ||
        (method.Attributes & ~MethodAttributes.HideBySig) != (MethodAttributes.Public | MethodAttributes.Static) ||
        !reader.GetBlobBytes(method.Signature).SequenceEqual(new byte[] {0, 1, 8, 8}))
        throw new InvalidDataException("wrong wrapper");
    return body.GetILBytes()!;
}

static int Operand(byte[] il, int offset, byte opcode)
{
    if (il[offset] != opcode) throw new InvalidDataException("wrong opcode");
    return BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(offset + 1));
}

void CheckCall(byte[] il, int offset, byte opcode, int rid, string type, string member, string signature)
{
    var target = md.GetMemberReference(MetadataTokens.MemberReferenceHandle(rid));
    if (Operand(il, offset, opcode) != 0x0A000000 + rid || TypeName(target.Parent) != (Runtime, type) ||
        md.GetString(target.Name) != member ||
        Signatures.Method(target.DecodeMethodSignature(names, 0)) != signature)
        throw new InvalidDataException($"invalid {member}");
}

void Handle(byte[] il, int offset) =>
    CheckCall(il, offset, 0x28, 1, "System.Type", "GetTypeFromHandle",
        "cc=00 arity=0 required=1 (valuetype [System.Runtime]System.RuntimeTypeHandle)->class [System.Runtime]System.Type");

string[] prefixes = ["Literal", "Static", "Init", "Flags", "Value", "Type"];
string[] properties = ["IsLiteral", "IsStatic", "IsInitOnly", "Attributes"];
for (int i = 0; i < 46; i++)
for (int j = 0; j < prefixes.Length; j++)
{
    string method = prefixes[j] + i.ToString("D2");
    int rid = 6 * i + j + 1;
    var il = Read(info, "LiteralInfo", "LiteralInfo", rid, method);
    int owner = Operand(il, 0, 0xD0);
    var (identity, type) = TypeName(MetadataTokens.EntityHandle(owner));
    Handle(il, 5);
    int operand = Operand(il, 10, 0x72);
    if ((operand >> 24) != 0x70) throw new InvalidDataException("wrong field name");
    string field = md.GetUserString(MetadataTokens.UserStringHandle(operand & 0xFFFFFF));
    CheckCall(il, 15, 0x6F, 2, "System.Type", "GetField",
        "cc=20 arity=0 required=1 (String)->class [System.Runtime]System.Reflection.FieldInfo");
    const string FieldInfo = "System.Reflection.FieldInfo";
    if (j < 4)
    {
        string result = j == 3 ? "valuetype [System.Runtime]System.Reflection.FieldAttributes" : "Boolean";
        CheckCall(il, 20, 0x6F, 3 + j, FieldInfo, "get_" + properties[j],
            "cc=20 arity=0 required=0 ()->" + result);
    }
    else
    {
        if (il[20] != 0x14) throw new InvalidDataException("GetValue requires null target");
        CheckCall(il, 21, 0x6F, 7, FieldInfo, "GetValue", "cc=20 arity=0 required=1 (Object)->Object");
        if (j == 4)
        {
            var unboxed = TypeName(MetadataTokens.EntityHandle(Operand(il, 26, 0xA5)));
            if (unboxed != (Runtime, type == "System.Char" ? "System.Char" : "System.Int32"))
                throw new InvalidDataException("unexpected result type");
        }
        else
        {
            CheckCall(il, 26, 0x6F, 8, "System.Object", "GetType",
                "cc=20 arity=0 required=0 ()->class [System.Runtime]System.Type");
            if (Operand(il, 31, 0xD0) != owner) throw new InvalidDataException("wrong boxed type");
            Handle(il, 36);
            CheckCall(il, 41, 0x28, 9, "System.Type", "op_Equality",
                "cc=00 arity=0 required=2 (class [System.Runtime]System.Type,class [System.Runtime]System.Type)->Boolean");
        }
    }
    int end = j switch { 4 => 31, 5 => 46, _ => 25 };
    if (!il.AsSpan(end).SequenceEqual(new byte[] {2, 0x61, 0x2A}))
        throw new InvalidDataException("invalid result projection");
    Console.WriteLine($"{method}\t{0x06000000 + rid:X8}\t{Convert.ToHexString(il)}\t{identity}\t{type}\t{field}");
}
for (int i = 0; i < 5577; i++)
{
    string method = $"F{i:D5}";
    var il = Read(inline, "Inline", "InlineCases", i + 1, method);
    Console.WriteLine($"{method}\t{0x06000001 + i:X8}\t{Convert.ToHexString(il)}");
}
