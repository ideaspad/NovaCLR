using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

// Emit explicit text MemberRefs, preserving virtual dispatch for String.ToString.
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
const string owner = "TextRefs";
var md = new MetadataBuilder();
var code = new BlobBuilder();
var bodies = new MethodBodyStreamEncoder(code);
var id = new Guid("901e4999-5f46-46bf-b27f-8f3af0682bee");
StringHandle Name(string s) => md.GetOrAddString(s);
md.AddModule(0, Name(owner + ".dll"), md.GetOrAddGuid(id), default, default);
md.AddAssembly(Name(owner), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
var runtime = md.AddAssemblyReference(Name("System.Runtime"), new Version(10, 0, 0, 0), default,
    md.GetOrAddBlob(Convert.FromHexString("B03F5F7F11D50A3A")), 0, default);
TypeReferenceHandle TypeRef(string name) => md.AddTypeReference(runtime, Name("System"), Name(name));
MemberReferenceHandle Member(EntityHandle parent, string name, params byte[] signature) =>
    md.AddMemberReference(parent, Name(name), md.GetOrAddBlob(signature));
var objectType = TypeRef("Object");
var text = TypeRef("String");
var rune = md.AddTypeReference(runtime, Name("System.Text"), Name("Rune"));
var builder = md.AddTypeReference(runtime, Name("System.Text"), Name("StringBuilder"));
var comparison = TypeRef("StringComparison");
var stringLength = Member(text, "get_Length", 0x20, 0, 8);
var substring = Member(text, "Substring", 0x20, 1, 0x0e, 8);
var ordinalHash = Member(text, "GetHashCode", 0x20, 1, 8, 0x11, (byte)CodedIndex.TypeDefOrRef(comparison));
var runeCtor = Member(rune, ".ctor", 0x20, 1, 1, 8);
var builderCtor = Member(builder, ".ctor", 0x20, 1, 1, 0x0e);
var handler = md.AddTypeReference(runtime, Name("System.Runtime.CompilerServices"), Name("DefaultInterpolatedStringHandler"));
var handlerCtor = Member(handler, ".ctor", 0x20, 2, 1, 8, 8);
var appendLiteral = Member(handler, "AppendLiteral", 0x20, 1, 1, 0x0e);
var handlerLocal = md.AddStandaloneSignature(md.GetOrAddBlob(
    new byte[] { 7, 1, 0x11, (byte)CodedIndex.TypeDefOrRef(handler) }));
var hashLocal = md.AddStandaloneSignature(md.GetOrAddBlob(new byte[] { 7, 1, 8 }));
var runeLocal = md.AddStandaloneSignature(md.GetOrAddBlob(
    new byte[] { 7, 1, 0x11, (byte)CodedIndex.TypeDefOrRef(rune) }));
md.AddTypeDefinition(0, default, Name("<Module>"), default, MetadataTokens.FieldDefinitionHandle(1),
    MetadataTokens.MethodDefinitionHandle(1));
md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
    default, Name(owner), objectType, MetadataTokens.FieldDefinitionHandle(1), MetadataTokens.MethodDefinitionHandle(1));
var entries = new List<(string Name, int Offset, int Token, string Type, string Method)>();

foreach (var (parent, typeName, op) in new[]
{
    (rune, "System.Text.Rune", "GetHashCode"),
    (rune, "System.Text.Rune", "ToString"),
    (text, "System.String", "Equals"),
    (text, "System.String", "GetHashCode"),
    (builder, "System.Text.StringBuilder", "ToString"),
    (handler, "System.Runtime.CompilerServices.DefaultInterpolatedStringHandler", "ToString"),
    (rune, "System.Text.Rune", "Equals")
})
{
    var il = new InstructionEncoder(new BlobBuilder());
    if (parent == handler)
    {
        il.LoadConstantI4(2);
        il.LoadConstantI4(0);
        il.OpCode(ILOpCode.Newobj);
        il.Token(handlerCtor);
        il.StoreLocal(0);
        il.LoadLocalAddress(0);
        il.LoadString(md.GetOrAddUserString("az"));
        il.LoadArgument(0);
        il.LoadConstantI4(1);
        il.OpCode(ILOpCode.And);
        il.OpCode(ILOpCode.Callvirt);
        il.Token(substring);
        il.Call(appendLiteral);
        il.LoadLocalAddress(0);
    }
    else if (parent == rune)
    {
        // The five host inputs map to valid BMP and supplementary code points.
        il.LoadArgument(0);
        il.LoadConstantI4(0x1ffff);
        il.OpCode(ILOpCode.And);
        il.OpCode(ILOpCode.Newobj);
        il.Token(runeCtor);
        il.StoreLocal(0);
        il.LoadLocalAddress(0);
        if (op == "Equals")
        {
            il.LoadConstantI4(0);
            il.OpCode(ILOpCode.Newobj);
            il.Token(runeCtor);
            il.OpCode(ILOpCode.Box);
            il.Token(rune);
        }
    }
    else
    {
        il.LoadString(md.GetOrAddUserString("z"));
        il.LoadArgument(0);
        il.LoadConstantI4(1);
        il.OpCode(ILOpCode.And);
        il.OpCode(ILOpCode.Callvirt);
        il.Token(substring);
        if (parent == builder)
        {
            il.OpCode(ILOpCode.Newobj);
            il.Token(builderCtor);
        }
        else if (op == "Equals") il.LoadString(md.GetOrAddUserString("z"));
        else
        {
            il.OpCode(ILOpCode.Dup);
            il.LoadConstantI4((int)StringComparison.Ordinal);
            il.OpCode(ILOpCode.Callvirt);
            il.Token(ordinalHash);
            il.StoreLocal(0);
        }
    }

    var target = op switch
    {
        "Equals" => Member(parent, op, 0x20, 1, 2, 0x1c),
        "GetHashCode" => Member(parent, op, 0x20, 0, 8),
        _ => Member(parent, op, 0x20, 0, 0x0e)
    };
    string entry = typeName.Split('.').Last() + op;
    entries.Add((entry, il.Offset, MetadataTokens.GetToken(target), typeName, op));
    il.Call(target);
    if (op == "ToString")
    {
        il.OpCode(ILOpCode.Callvirt);
        il.Token(stringLength);
    }
    if (op == "GetHashCode" && parent == text)
    {
        // Compare within each process since the string hash is salted.
        il.LoadLocal(0);
        il.OpCode(ILOpCode.Ceq);
    }
    il.OpCode(ILOpCode.Ret);
    md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
        Name(entry), md.GetOrAddBlob(new byte[] { 0, 1, 8, 8 }),
        bodies.AddMethodBody(il, 4, parent == rune ? runeLocal : parent == handler ? handlerLocal : hashLocal, MethodBodyAttributes.InitLocals),
        MetadataTokens.ParameterHandle(1));
}
var charSpan = TypeRef("ReadOnlySpan`1");
byte[] view = [0x15, 0x11, (byte)CodedIndex.TypeDefOrRef(charSpan), 1, 3];
var length = Member(md.AddTypeSpecification(md.GetOrAddBlob(view)), "get_Length", 0x20, 0, 8);
var viewLocal = md.AddStandaloneSignature(md.GetOrAddBlob((byte[])[7, 1, .. view]));
foreach (var op in new[] { "ToString", "op_Implicit" })
{
    var il = new InstructionEncoder(new BlobBuilder());
    il.LoadString(md.GetOrAddUserString("z"));
    il.LoadArgument(0);
    il.LoadConstantI4(1);
    il.OpCode(ILOpCode.And);
    il.OpCode(ILOpCode.Callvirt);
    il.Token(substring);
    var target = op == "ToString" ? Member(text, op, 0x20, 0, 0x0e) : Member(text, op, [0, 1, .. view, 0x0e]);
    string entry = op == "ToString" ? "StringToString" : "StringImplicit";
    entries.Add((entry, il.Offset, MetadataTokens.GetToken(target), "System.String", op));
    if (op == "ToString")
    {
        il.OpCode(ILOpCode.Callvirt);
        il.Token(target);
        il.OpCode(ILOpCode.Callvirt);
        il.Token(stringLength);
    }
    else
    {
        il.Call(target);
        il.StoreLocal(0);
        il.LoadLocalAddress(0);
        il.Call(length);
    }
    il.OpCode(ILOpCode.Ret);
    md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
        Name(entry), md.GetOrAddBlob(new byte[] { 0, 1, 8, 8 }),
        bodies.AddMethodBody(il, 3, viewLocal, MethodBodyAttributes.InitLocals), MetadataTokens.ParameterHandle(1));
}
var pe = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(md),
    code, deterministicIdProvider: _ => new BlobContentId(id, 0));
var output = new BlobBuilder();
pe.Serialize(output);
byte[] image = output.ToArray();
File.WriteAllBytes(owner + ".dll", image);
var fixture = Assembly.Load(image).GetType(owner, true)!;
using var rows = new StreamWriter("cases.tsv");
using var sites = new StreamWriter("sites.tsv");
var declared = new HashSet<(Type, string)>();
foreach (var entry in entries)
{
    var method = fixture.GetMethod(entry.Name)!;
    var il = method.GetMethodBody()!.GetILAsByteArray()!;
    int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(entry.Offset + 1));
    var target = (MethodInfo)method.Module.ResolveMethod(token)!;
    var definition = target.DeclaringType!;
    var parameters = target.GetParameters();
    bool signature = entry.Method switch
    {
        "Equals" => target.ReturnType == typeof(bool) && parameters.Length == 1 &&
                    parameters[0].ParameterType == typeof(object),
        "GetHashCode" => target.ReturnType == typeof(int) && parameters.Length == 0,
        "ToString" => target.ReturnType == typeof(string) && parameters.Length == 0,
        "op_Implicit" => target.ReturnType == typeof(ReadOnlySpan<char>) && parameters.Length == 1 &&
                         parameters[0].ParameterType == typeof(string),
        _ => false
    };
    bool conversion = entry.Method == "op_Implicit";
    if (il[entry.Offset] != (entry.Name == "StringToString" ? 0x6f : 0x28) || token != entry.Token || token >> 24 != 10 ||
        definition.FullName != entry.Type || target.Name != entry.Method || !target.IsPublic ||
        !signature || target.IsVirtual == conversion || target.IsStatic != conversion || !declared.Add((definition, entry.Method)))
        throw new InvalidDataException(entry.Name);
    var call = method.CreateDelegate<Func<int, int>>();
    var values = new[] { 0, 1, -1, int.MinValue, int.MaxValue }.Select(call);
    rows.WriteLine($"{owner}\t{entry.Name}\t{string.Join("\t", values)}");
    sites.WriteLine($"{owner}::{entry.Name}\tIL_{entry.Offset:X4}\t{il[entry.Offset]:X2}\t{token:X8}\t" +
                    $"{owner}::{entry.Name}\t{method.MetadataToken:X8}");
}
Console.WriteLine($"{Environment.Version} {declared.Count}");
