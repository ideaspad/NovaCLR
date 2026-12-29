using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
var md = new MetadataBuilder();
var bodies = new BlobBuilder();
var stream = new MethodBodyStreamEncoder(bodies);
StringHandle S(string name) => md.GetOrAddString(name);
BlobHandle Sig(params byte[] data) => md.GetOrAddBlob(data);
var mvid = md.GetOrAddGuid(new Guid(args.Length == 1 ? "81035CCC-A1BA-4F52-8FEF-4AB4E27504F9" : "CC95CBF7-339A-4910-BBD0-C8F114EAB29D"));
md.AddModule(0, S("LoadNames.dll"), mvid, default, default);
md.AddAssembly(S("LoadNames"), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.Sha256);
AssemblyReferenceHandle Library(string name, int major) =>
    md.AddAssemblyReference(S(name), new Version(major, 0, 0, 0), default,
        Sig(Convert.FromHexString("b03f5f7f11d50a3a")), 0, default);
var core = Library("System.Runtime", 10);
var vb = Library("Microsoft.VisualBasic.Core", 15);
TypeReferenceHandle Basic(string name) => md.AddTypeReference(vb, S("Microsoft.VisualBasic"), S(name));
TypeReferenceHandle Runtime(string name) => md.AddTypeReference(core, S("System"), S(name));
byte Id(TypeReferenceHandle type) => checked((byte)CodedIndex.TypeDefOrRef(type));
var field = MetadataTokens.FieldDefinitionHandle(1);
var first = MetadataTokens.MethodDefinitionHandle(1);
md.AddTypeDefinition(0, default, S("<Module>"), default, field, first);
md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
    default, S("LoadNames"), Runtime("Object"), field, first);
var constants = Basic("Constants");
var result = Basic("MsgBoxResult");
var style = Basic("MsgBoxStyle");
var single = Runtime("Single");
var real = Runtime("Double");
var narrow = Runtime("SByte");
var caught = Runtime("MissingFieldException");
var local = md.AddStandaloneSignature(Sig(7, 1, 8));
var refused = new List<string>();

void Emit(string name, TypeReferenceHandle owner, string fieldName, byte[] signature,
          bool reject = false, ILOpCode op = ILOpCode.Ldsfld, bool pop = true)
{
    var member = md.AddMemberReference(owner, S(fieldName), Sig(signature));
    var inner = new InstructionEncoder(new BlobBuilder());
    if (op == ILOpCode.Stsfld) inner.LoadArgument(0);
    inner.OpCode(op);
    inner.Token(member);
    if (pop)
    {
        if (op != ILOpCode.Stsfld) inner.OpCode(ILOpCode.Pop);
        inner.LoadConstantI4(0);
    }
    inner.OpCode(ILOpCode.Ret);
    var target = md.AddMethodDefinition(MethodAttributes.Private | MethodAttributes.Static, MethodImplAttributes.IL,
        S("_" + name), Sig(0, 1, 8, 8), stream.AddMethodBody(inner, 1), MetadataTokens.ParameterHandle(1));

    // Resolution can happen on entering the callee. Only a caller catches that failure.
    var flow = new ControlFlowBuilder();
    var il = new InstructionEncoder(new BlobBuilder(), flow);
    var start = il.DefineLabel();
    var handler = il.DefineLabel();
    var end = il.DefineLabel();
    il.MarkLabel(start);
    il.LoadArgument(0);
    il.Call(target);
    il.StoreLocal(0);
    il.Branch(ILOpCode.Leave_s, end);
    il.MarkLabel(handler);
    il.OpCode(ILOpCode.Pop);
    il.LoadConstantI4(197);
    il.StoreLocal(0);
    il.Branch(ILOpCode.Leave_s, end);
    il.MarkLabel(end);
    il.LoadLocal(0);
    il.LoadArgument(0);
    il.OpCode(ILOpCode.Xor);
    il.OpCode(ILOpCode.Ret);
    flow.AddCatchRegion(start, handler, handler, end, caught);
    md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
        S(name), Sig(0, 1, 8, 8), stream.AddMethodBody(il, 2, local), MetadataTokens.ParameterHandle(1));
    if (reject) refused.Add(name);
}

if (args.Length == 1)
{
    var binder = Library("Microsoft.CSharp", 10);
    int index = 0;
    foreach (var row in File.ReadLines(args[0]))
    {
        var parts = row.Split('\t');
        var assembly = parts[1].Split(',')[0] switch
        {
            "System.Runtime" => core,
            "Microsoft.CSharp" => binder,
            _ => throw new InvalidOperationException(row)
        };
        var type = parts[2];
        int split = type.LastIndexOf('.');
        var owner = md.AddTypeReference(assembly, S(type[..split]), S(type[(split + 1)..]));
        Emit($"B{index:D2}", owner, parts[3], [6, 2], pop: false);
        Emit($"S{index:D2}", owner, parts[3], [6, 14]);
        ++index;
    }
}
else
{
    Emit("Exact", constants, "vbAbort", [6, 0x11, Id(result)]);
    Emit("Underlying", constants, "vbAbort", [6, 8]);
    Emit("DifferentEnum", constants, "vbAbort", [6, 0x11, Id(style)]);
    Emit("DifferentWidth", constants, "vbHide", [6, 0x11, Id(result)]);
    Emit("Float", single, "NaN", [6, 13]);
    Emit("Double", real, "NaN", [6, 12]);
    Emit("Signedness", narrow, "MinValue", [6, 5]);
    // These methods can only verify when their MemberRef controls the stack type.
    Emit("DeclaredI4", real, "NaN", [6, 8], pop: false);
    var character = Runtime("Char");
    Emit("EnumAsBoolean", constants, "vbAbort", [6, 2], pop: false);
    Emit("EnumAsString", constants, "vbAbort", [6, 14]);
    Emit("NullAsBoolean", constants, "vbNullString", [6, 2], pop: false);
    Emit("DoubleAsString", real, "NaN", [6, 14]);
    Emit("CharAsBoolean", character, "MinValue", [6, 2], pop: false);
    Emit("CharAsString", character, "MaxValue", [6, 14]);
    Emit("DeclaredR4", constants, "vbAbort", [6, 12], reject: true, pop: false);

    Emit("DeclaredI8", constants, "vbAbort", [6, 10], reject: true, pop: false);
    Emit("StringAsInt", constants, "vbAbort", [6, 14], reject: true, pop: false);
    Emit("StringAddress", character, "MaxValue", [6, 14], true, ILOpCode.Ldsflda);
    Emit("BooleanStore", character, "MinValue", [6, 2], true, ILOpCode.Stsfld);
    Emit("StringTrailing", real, "NaN", [6, 14, 0], true);
    Emit("BooleanTrailing", real, "NaN", [6, 2, 0], true);
    Emit("UnknownString", character, "maxValue", [6, 14], true);
    Emit("ClassAsValue", constants, "vbAbort", [6, 0x11, Id(constants)], true);
    Emit("UnknownEnum", constants, "vbAbort", [6, 0x11, Id(Basic("NoSuchEnum"))], true);
    Emit("WrongOwner", Basic("MsgBoxStyle"), "vbAbort", [6, 8], true);
    Emit("WrongCase", real, "NAN", [6, 12], true);
    Emit("WrongVersion", md.AddTypeReference(Library("System.Runtime", 9), S("System"), S("Double")), "NaN", [6, 12], true);
    Emit("Address", constants, "vbAbort", [6, 0x11, Id(style)], true, ILOpCode.Ldsflda);
    Emit("Store", constants, "vbAbort", [6, 0x11, Id(style)], true, ILOpCode.Stsfld);
    Emit("Trailing", real, "NaN", [6, 12, 0], true);
    Emit("MissingType", real, "NaN", [6], true);
    Emit("VoidType", real, "NaN", [6, 1], true);
    Emit("Noncanonical", constants, "vbAbort", [6, 0x11, 0x80, Id(style)], true);
    Emit("NullTypeRef", constants, "vbAbort", [6, 0x11, 1], true);
    Emit("WrongTable", constants, "vbAbort", [6, 0x11, 6], true);
    Emit("Truncated", constants, "vbAbort", [6, 0x11, 0x80], true);
    Emit("Recovery", real, "Epsilon", [6, 13]);
}

var image = new BlobBuilder();
var pe = new ManagedPEBuilder(new PEHeaderBuilder(imageCharacteristics: Characteristics.ExecutableImage | Characteristics.Dll),
    new MetadataRootBuilder(md), bodies, flags: CorFlags.ILOnly);
pe.Serialize(image);
File.WriteAllBytes("LoadNames.dll", image.ToArray());
var host = Assembly.Load(image.ToArray()).GetType("LoadNames")!;
using var valid = new StreamWriter("valid.tsv");
using var denied = new StreamWriter("denied.tsv");
foreach (var method in host.GetMethods(BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly))
{
    var line = "LoadNames\t" + method.Name;
    if (refused.Contains(method.Name))
    {
        denied.WriteLine(line + "\t0\t0\t0\t0\t0");
        continue;
    }
    foreach (var x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
    {
        int actual = (int)method.Invoke(null, new object[] { x })!;
        if (actual != (197 ^ x)) throw new InvalidOperationException(method.Name);
        line += "\t" + actual;
    }
    valid.WriteLine(line);
}
