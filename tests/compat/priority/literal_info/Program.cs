using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Security.Cryptography;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (args.Length != 1 || Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
const string image = "LiteralInfo";
var md = new MetadataBuilder();
var code = new BlobBuilder();
var bodies = new MethodBodyStreamEncoder(code);
var names = new Dictionary<string, int>();
StringHandle S(string name) => md.GetOrAddString(name);
BlobHandle Sig(params byte[] blob) => md.GetOrAddBlob(blob);
md.AddModule(0, S(image + ".dll"), md.GetOrAddGuid(new Guid("b50b67ae-1ec4-43ad-a369-fb8e905781d0")), default, default);
md.AddAssembly(S(image), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.Sha256);

var libraries = new Dictionary<string, AssemblyReferenceHandle>();
var types = new Dictionary<(string, string), TypeReferenceHandle>();
TypeReferenceHandle Ref(string name, string library = "System.Runtime")
{
    if (types.TryGetValue((name, library), out var type)) return type;
    if (!libraries.TryGetValue(library, out var assembly))
        libraries[library] = assembly = md.AddAssemblyReference(S(library), new Version(10, 0, 0, 0),
            default, Sig(Convert.FromHexString("b03f5f7f11d50a3a")), 0, default);
    int dot = name.LastIndexOf('.');
    return types[(name, library)] = md.AddTypeReference(assembly, S(name[..dot]), S(name[(dot + 1)..]));
}
byte Index(EntityHandle type)
{
    int coded = CodedIndex.TypeDefOrRef(type);
    return coded < 128 ? (byte)coded : throw new InvalidDataException();
}

var firstField = MetadataTokens.FieldDefinitionHandle(1);
var firstMethod = MetadataTokens.MethodDefinitionHandle(1);
md.AddTypeDefinition(0, default, S("<Module>"), default, firstField, firstMethod);
var obj = Ref("System.Object");
var local = md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
    default, S(image), obj, firstField, firstMethod);
md.AddFieldDefinition(FieldAttributes.Public | FieldAttributes.Static | FieldAttributes.InitOnly,
    S("ReadOnly"), Sig(6, 8));
var type = Ref("System.Type");
var fieldInfo = Ref("System.Reflection.FieldInfo");
var fromHandle = md.AddMemberReference(type, S("GetTypeFromHandle"),
    Sig(0, 1, 0x12, Index(type), 0x11, Index(Ref("System.RuntimeTypeHandle"))));
var getField = md.AddMemberReference(type, S("GetField"), Sig(0x20, 1, 0x12, Index(fieldInfo), 0x0e));
var literal = md.AddMemberReference(fieldInfo, S("get_IsLiteral"), Sig(0x20, 0, 2));
var isStatic = md.AddMemberReference(fieldInfo, S("get_IsStatic"), Sig(0x20, 0, 2));
var initOnly = md.AddMemberReference(fieldInfo, S("get_IsInitOnly"), Sig(0x20, 0, 2));
var attributes = md.AddMemberReference(fieldInfo, S("get_Attributes"),
    Sig(0x20, 0, 0x11, Index(Ref("System.Reflection.FieldAttributes"))));
var value = md.AddMemberReference(fieldInfo, S("GetValue"), Sig(0x20, 1, 0x1c, 0x1c));
var getType = md.AddMemberReference(obj, S("GetType"), Sig(0x20, 0, 0x12, Index(type)));
var equal = md.AddMemberReference(type, S("op_Equality"), Sig(0, 2, 2, 0x12, Index(type), 0x12, Index(type)));
var raw = md.AddMemberReference(fieldInfo, S("GetRawConstantValue"), Sig(0x20, 0, 0x1c));
var i4 = Ref("System.Int32");
var character = Ref("System.Char");

void Emit(string name, EntityHandle owner, string field, MemberReferenceHandle member, int expected,
          TypeReferenceHandle unbox = default, bool checkType = false)
{
    var il = new InstructionEncoder(new BlobBuilder());
    il.OpCode(ILOpCode.Ldtoken); il.Token(owner);
    il.Call(fromHandle);
    il.LoadString(md.GetOrAddUserString(field));
    il.OpCode(ILOpCode.Callvirt); il.Token(getField);
    if (member == value) il.OpCode(ILOpCode.Ldnull);
    il.OpCode(ILOpCode.Callvirt); il.Token(member);
    if (checkType)
    {
        il.OpCode(ILOpCode.Callvirt); il.Token(getType);
        il.OpCode(ILOpCode.Ldtoken); il.Token(owner);
        il.Call(fromHandle);
        il.Call(equal);
    }
    else if (!unbox.IsNil)
    {
        il.OpCode(ILOpCode.Unbox_any); il.Token(unbox);
    }
    il.LoadArgument(0);
    il.OpCode(ILOpCode.Xor);
    il.OpCode(ILOpCode.Ret);
    md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
        S(name), Sig(0, 1, 8, 8), bodies.AddMethodBody(il, maxStack: 2), MetadataTokens.ParameterHandle(1));
    names.Add(name, expected);
}

int id = 0;
foreach (var line in File.ReadLines(args[0]))
{
    var parts = line.Split('\t');
    var library = new AssemblyName(parts[1]);
    var owner = Ref(parts[2], library.Name!);
    var live = Assembly.Load(library).GetType(parts[2], true)!;
    string field = parts[3];
    var info = live.GetField(field, BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly)!;
    bool isChar = parts[4] == "Char";
    var boxed = info.GetValue(null)!;
    var constant = info.GetRawConstantValue()!;
    if (!info.IsLiteral || boxed.GetType() != live || info.FieldType != live ||
        constant.GetType() != (isChar ? typeof(char) : typeof(int)) ||
        Convert.ToInt32(boxed) != Convert.ToInt32(constant))
        throw new InvalidDataException(line);
    string key = (id++).ToString("D2");
    Emit("Literal" + key, owner, field, literal, Convert.ToInt32(info.IsLiteral));
    Emit("Static" + key, owner, field, isStatic, Convert.ToInt32(info.IsStatic));
    Emit("Init" + key, owner, field, initOnly, Convert.ToInt32(info.IsInitOnly));
    Emit("Flags" + key, owner, field, attributes, (int)info.Attributes);
    Emit("Value" + key, owner, field, value, Convert.ToInt32(boxed), isChar ? character : i4);
    Emit("Type" + key, owner, field, value, 1, checkType: true);
}
if (id != 46) throw new InvalidDataException();
Emit("ReadOnlyValue", local, "ReadOnly", value, 0, i4);
Emit("Control", character, "MaxValue", raw, char.MaxValue, character);

var pe = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(md), code,
    deterministicIdProvider: blobs => {
        using var hash = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
        foreach (var blob in blobs) hash.AppendData(blob.GetBytes());
        return BlobContentId.FromHash(hash.GetHashAndReset());
    });
var bytes = new BlobBuilder();
pe.Serialize(bytes);
var data = bytes.ToArray();
File.WriteAllBytes(image + ".dll", data);
var probe = Assembly.Load(data).GetType(image, true)!;
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
foreach (var (name, expected) in names)
{
    var method = probe.GetMethod(name)!;
    var outputs = inputs.Select(x => (int)method.Invoke(null, [x])!).ToArray();
    if (!outputs.SequenceEqual(inputs.Select(x => expected ^ x))) throw new InvalidDataException(name);
    var il = Convert.ToHexString(method.GetMethodBody()!.GetILAsByteArray()!);
    Console.WriteLine($"{name}\t{method.MetadataToken:X8}\t{il}\t{string.Join('\t', outputs)}");
}
