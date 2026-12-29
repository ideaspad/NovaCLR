using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
const string owner = "DynamicRefs";
var md = new MetadataBuilder();
var code = new BlobBuilder();
var bodies = new MethodBodyStreamEncoder(code);
var id = new Guid("7e18f08f-29c9-4652-b1e4-61640c660fd5");
StringHandle Name(string s) => md.GetOrAddString(s);
md.AddModule(0, Name(owner + ".dll"), md.GetOrAddGuid(id), default, default);
md.AddAssembly(Name(owner), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
AssemblyReferenceHandle Framework(string name) => md.AddAssemblyReference(Name(name),
    new Version(10, 0, 0, 0), default, md.GetOrAddBlob(Convert.FromHexString("B03F5F7F11D50A3A")), 0, default);
var runtime = Framework("System.Runtime");
var expressions = Framework("System.Linq.Expressions");
TypeReferenceHandle SystemType(string name) => md.AddTypeReference(runtime, Name("System"), Name(name));
TypeReferenceHandle Dynamic(string name) => md.AddTypeReference(expressions, Name("System.Dynamic"), Name(name));
TypeReferenceHandle Expr(string name) => md.AddTypeReference(expressions, Name("System.Linq.Expressions"), Name(name));
var obj = SystemType("Object");
var i32 = SystemType("Int32");
var str = SystemType("String");
var type = SystemType("Type");
var voidType = SystemType("Void");
var handle = SystemType("RuntimeTypeHandle");
var expression = Expr("Expression");
var constant = Expr("ConstantExpression");
var operation = Expr("ExpressionType");
var meta = Dynamic("DynamicMetaObject");
var info = Dynamic("CallInfo");
var families = new[] { "BinaryOperation", "Convert", "CreateInstance", "DeleteIndex", "DeleteMember",
    "GetIndex", "GetMember", "Invoke", "InvokeMember", "SetIndex", "SetMember", "UnaryOperation" };
var binders = families.ToDictionary(x => x, x => Dynamic(x + "Binder"));
byte Enc(TypeReferenceHandle t)
{
    int encoded = CodedIndex.TypeDefOrRef(t);
    return encoded < 128 ? (byte)encoded : throw new InvalidDataException("TypeRef compression");
}
MemberReferenceHandle Ref(TypeReferenceHandle parent, string name, params byte[] sig) =>
    md.AddMemberReference(parent, Name(name), md.GetOrAddBlob(sig));
var methodCount = 0;
MethodDefinitionHandle NextMethod() => MetadataTokens.MethodDefinitionHandle(methodCount + 1);
void Class(string name, EntityHandle parent, TypeAttributes flags) =>
    md.AddTypeDefinition(flags, default, Name(name), parent, MetadataTokens.FieldDefinitionHandle(1), NextMethod());
Class("<Module>", default, 0);
Class(owner, obj, TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed);

// The first 26 MemberRefs name concrete overrides directly. Roslyn normally
// emits a token for the original virtual slot, obscuring which override ran.
var calls = new List<(string Family, string Op, MemberReferenceHandle Target)>();
foreach (var family in families)
{
    var parent = binders[family];
    calls.Add((family, "Bind", Ref(parent, "Bind", 0x20, 2, 0x12, Enc(meta),
        0x12, Enc(meta), 0x1d, 0x12, Enc(meta))));
    calls.Add((family, "get_ReturnType", Ref(parent, "get_ReturnType", 0x20, 0, 0x12, Enc(type))));
}
calls.Add(("CallInfo", "Equals", Ref(info, "Equals", 0x20, 1, 2, 0x1c)));
calls.Add(("CallInfo", "GetHashCode", Ref(info, "GetHashCode", 0x20, 0, 8)));
var createConstant = Ref(expression, "Constant", 0, 1, 0x12, Enc(constant), 0x1c);
var expressionType = Ref(expression, "get_Type", 0x20, 0, 0x12, Enc(type));
var createMeta = Ref(meta, "Create", 0, 2, 0x12, Enc(meta), 0x1c, 0x12, Enc(expression));
var readValue = Ref(meta, "get_Value", 0x20, 0, 0x1c);
var getType = Ref(type, "GetTypeFromHandle", 0, 1, 0x12, Enc(type), 0x11, Enc(handle));
var createInfo = Ref(info, ".ctor", 0x20, 2, 1, 8, 0x1d, 0x0e);
var types = new Dictionary<string, MethodDefinitionHandle>();
int firstCtor = calls.Count + 1;
foreach (var family in families)
{
    types[family] = MetadataTokens.MethodDefinitionHandle(firstCtor);
    firstCtor += family == "InvokeMember" ? 3 : 2;
}
var entries = new List<(string Name, int Offset, int Token, string Type, string Method)>();
void Emit(InstructionEncoder il, ILOpCode opcode, EntityHandle token)
{
    il.OpCode(opcode);
    il.Token(token);
}
void Method(InstructionEncoder il, string name, MethodAttributes flags, params byte[] sig)
{
    md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.HideBySig | flags,
        MethodImplAttributes.IL, Name(name), md.GetOrAddBlob(sig), bodies.AddMethodBody(il, 10),
        MetadataTokens.ParameterHandle(1));
    ++methodCount;
}
void Meta(InstructionEncoder il, bool invert)
{
    il.LoadArgument(0);
    if (invert) il.OpCode(ILOpCode.Not);
    Emit(il, ILOpCode.Box, i32);
    il.OpCode(ILOpCode.Dup);
    il.Call(createConstant);
    il.Call(createMeta);
}
void Info(InstructionEncoder il)
{
    il.LoadConstantI4(0);
    Emit(il, ILOpCode.Newarr, str);
    Emit(il, ILOpCode.Newobj, createInfo);
}
int Arity(string family) => family switch
{
    "GetMember" or "DeleteMember" or "Convert" or "UnaryOperation" => 0,
    "SetIndex" => 2,
    _ => 1
};
foreach (var (family, op, target) in calls)
{
    var il = new InstructionEncoder(new BlobBuilder());
    if (family == "CallInfo")
    {
        il.LoadArgument(0);
        il.LoadConstantI4(3);
        il.OpCode(ILOpCode.And);
        Info(il);
        if (op == "Equals") { il.LoadConstantI4(1); Info(il); }
    }
    else
    {
        Emit(il, ILOpCode.Newobj, types[family]);
        if (op == "Bind")
        {
            Meta(il, false);
            int arity = Arity(family);
            il.LoadConstantI4(arity);
            Emit(il, ILOpCode.Newarr, meta);
            for (int i = 0; i < arity; i++)
            {
                il.OpCode(ILOpCode.Dup);
                il.LoadConstantI4(i);
                Meta(il, i == arity - 1);
                il.OpCode(ILOpCode.Stelem_ref);
            }
        }
    }
    string entry = family + op;
    entries.Add((entry, il.Offset, MetadataTokens.GetToken(target),
        "System.Dynamic." + family + (family == "CallInfo" ? "" : "Binder"), op));
    il.Call(target);
    if (op == "Bind")
    {
        il.Call(readValue);
        Emit(il, ILOpCode.Unbox_any, i32);
    }
    if (op == "get_ReturnType")
    {
        if (family.StartsWith("Delete", StringComparison.Ordinal) || family == "Convert")
        {
            Emit(il, ILOpCode.Ldtoken, family == "Convert" ? i32 : voidType);
            il.Call(getType);
        }
        else
        {
            il.OpCode(ILOpCode.Ldnull);
            il.Call(createConstant);
            Emit(il, ILOpCode.Callvirt, expressionType);
        }
        il.OpCode(ILOpCode.Ceq);
        il.LoadArgument(0);
        il.OpCode(ILOpCode.Xor);
    }
    il.OpCode(ILOpCode.Ret);
    Method(il, entry, MethodAttributes.Static, 0, 1, 8, 8);
}

// A minimal implementation of each abstract binder. Each fallback returns
// the supplied target, argument, first index or assigned value. All metadata
// signatures refer to the framework abstractions, never local lookalikes.
foreach (var family in families)
{
    if (NextMethod() != types[family]) throw new InvalidDataException("MethodDef ordering");
    var parent = binders[family];
    Class("Probe" + family, parent, TypeAttributes.Sealed);
    var il = new InstructionEncoder(new BlobBuilder());
    il.LoadArgument(0);
    var ctorSig = new List<byte> { 0x20, 0, 1 };
    bool member = family.EndsWith("Member", StringComparison.Ordinal);
    bool array = family.EndsWith("Index", StringComparison.Ordinal) ||
                 family is "CreateInstance" or "Invoke" or "InvokeMember";
    if (member)
    {
        il.LoadString(md.GetOrAddUserString("Item"));
        il.LoadConstantI4(0);
        ctorSig.AddRange([0x0e, 2]);
        ctorSig[1] += 2;
    }
    if (array)
    {
        il.LoadConstantI4(1);
        Info(il);
        ctorSig.AddRange([0x12, Enc(info)]);
        ++ctorSig[1];
    }
    if (family == "Convert")
    {
        Emit(il, ILOpCode.Ldtoken, i32);
        il.Call(getType);
        il.LoadConstantI4(1);
        ctorSig.AddRange([0x12, Enc(type), 2]);
        ctorSig[1] = 2;
    }
    if (family.EndsWith("Operation", StringComparison.Ordinal))
    {
        il.LoadConstantI4(family == "BinaryOperation" ? 0 : 28);
        ctorSig.AddRange([0x11, Enc(operation)]);
        ctorSig[1] = 1;
    }
    il.Call(Ref(parent, ".ctor", ctorSig.ToArray()));
    il.OpCode(ILOpCode.Ret);
    Method(il, ".ctor", MethodAttributes.SpecialName | MethodAttributes.RTSpecialName, 0x20, 0, 1);
    bool value = family is "BinaryOperation" or "SetMember" or "SetIndex";
    var sig = new List<byte> { 0x20, 2, 0x12, Enc(meta), 0x12, Enc(meta) };
    if (array) { ++sig[1]; sig.AddRange([0x1d, 0x12, Enc(meta)]); }
    if (value) { ++sig[1]; sig.AddRange([0x12, Enc(meta)]); }
    sig.AddRange([0x12, Enc(meta)]);
    void Override(string name)
    {
        var body = new InstructionEncoder(new BlobBuilder());
        if (value) body.LoadArgument(array ? 3 : 2);
        else if (array)
        {
            body.LoadArgument(2);
            body.LoadConstantI4(0);
            body.OpCode(ILOpCode.Ldelem_ref);
        }
        else body.LoadArgument(1);
        body.OpCode(ILOpCode.Ret);
        Method(body, "Fallback" + name, MethodAttributes.Virtual, sig.ToArray());
    }
    Override(family);
    if (family == "InvokeMember") Override("Invoke");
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
    var declaring = target.DeclaringType!;
    if (il[entry.Offset] != 0x28 || token != entry.Token || token >> 24 != 10 ||
        declaring.FullName != entry.Type || target.Name != entry.Method || !target.IsPublic || target.IsStatic ||
        declaring.Assembly != typeof(System.Dynamic.CallInfo).Assembly || !declared.Add((declaring, entry.Method)))
        throw new InvalidDataException(entry.Name);
    var call = method.CreateDelegate<Func<int, int>>();
    var values = new[] { 0, 1, -1, int.MinValue, int.MaxValue }.Select(call);
    rows.WriteLine($"{owner}\t{entry.Name}\t{string.Join("\t", values)}");
    sites.WriteLine($"{owner}::{entry.Name}\tIL_{entry.Offset:X4}\t28\t{token:X8}\t" +
                    $"{owner}::{entry.Name}\t{method.MetadataToken:X8}");
}
Console.WriteLine($"{Environment.Version} {declared.Count}");
