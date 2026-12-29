using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
var metadata = new MetadataBuilder();
var bodies = new BlobBuilder();
var stream = new MethodBodyStreamEncoder(bodies);
var mvid = new Guid("3921b278-31fc-46ae-845e-22c4acf32d1b");
StringHandle Name(string name) => metadata.GetOrAddString(name);
metadata.AddModule(0, Name("NativeOps.dll"), metadata.GetOrAddGuid(mvid), default, default);
metadata.AddAssembly(Name("NativeOps"), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
var runtime = metadata.AddAssemblyReference(Name("System.Runtime"), new Version(10, 0, 0, 0),
    default, metadata.GetOrAddBlob(Convert.FromHexString("B03F5F7F11D50A3A")), 0, default);
TypeReferenceHandle SystemType(string type) => metadata.AddTypeReference(runtime, Name("System"), Name(type));
var overflow = SystemType("OverflowException");
metadata.AddTypeDefinition(0, default, Name("<Module>"), default, MetadataTokens.FieldDefinitionHandle(1),
    MetadataTokens.MethodDefinitionHandle(1));
metadata.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
    default, Name("NativeOps"), SystemType("Object"), MetadataTokens.FieldDefinitionHandle(1),
    MetadataTokens.MethodDefinitionHandle(1));
var scalar = metadata.GetOrAddBlob(new byte[] { 0, 1, 8, 8 });
var local = metadata.AddStandaloneSignature(metadata.GetOrAddBlob(new byte[] { 7, 1, 8 }));
var names = new List<string>();
void Define(string name, InstructionEncoder il, bool usesLocal = false)
{
    il.OpCode(ILOpCode.Ret);
    names.Add(name);
    metadata.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static,
        MethodImplAttributes.IL, Name(name), scalar, stream.AddMethodBody(il, 3, usesLocal ? local : default),
        MetadataTokens.ParameterHandle(1));
}

// C# normally lowers these operators to CLI arithmetic and conversion opcodes.
// Emit actual MemberRefs so that the runtime must resolve the operator signatures.
foreach (bool unsigned in new[] { false, true })
{
    var prefix = unsigned ? "U" : "";
    var owner = SystemType(prefix + "IntPtr");
    byte native = unsigned ? (byte)0x19 : (byte)0x18;
    byte narrow = unsigned ? (byte)9 : (byte)8;
    byte wide = unsigned ? (byte)11 : (byte)10;
    var convert = unsigned ? ILOpCode.Conv_u : ILOpCode.Conv_i;
    var extend = unsigned ? ILOpCode.Conv_u8 : ILOpCode.Conv_i8;
    MemberReferenceHandle Operator(string name, params byte[] signature) =>
        metadata.AddMemberReference(owner, Name("op_" + name), metadata.GetOrAddBlob(signature));

    foreach (string op in new[] { "Addition", "Subtraction", "Equality", "Inequality" })
    {
        bool comparison = op == "Equality" || op == "Inequality";
        var il = new InstructionEncoder(new BlobBuilder());
        il.LoadArgument(0);
        il.OpCode(convert);
        il.LoadConstantI4(comparison ? 1 : -27);
        if (comparison) il.OpCode(convert);
        il.Call(Operator(op, 0, 2, comparison ? (byte)2 : native, native, comparison ? native : (byte)8));
        il.OpCode(ILOpCode.Conv_i4);
        Define(prefix + op, il);
    }

    foreach (byte source in new[] { narrow, wide })
    {
        string size = source == narrow ? "32" : "64";
        var from = new InstructionEncoder(new BlobBuilder());
        from.LoadArgument(0);
        if (source == wide) from.OpCode(extend);
        from.Call(Operator("Explicit", 0, 1, native, source));
        from.LoadConstantI4(1);
        from.OpCode(ILOpCode.Shr_un);
        from.OpCode(ILOpCode.Conv_i4);
        Define(prefix + "From" + size, from);

        var target = Operator("Explicit", 0, 1, source, native);
        var to = new InstructionEncoder(new BlobBuilder());
        to.LoadArgument(0);
        to.OpCode(convert);
        to.Call(target);
        if (source == wide)
        {
            to.LoadConstantI4(1);
            to.OpCode(ILOpCode.Shr_un);
        }
        to.OpCode(ILOpCode.Conv_i4);
        Define(prefix + "To" + size, to);
        if (source != narrow) continue;

        var flow = new ControlFlowBuilder();
        var check = new InstructionEncoder(new BlobBuilder(), flow);
        var start = check.DefineLabel();
        var handler = check.DefineLabel();
        var done = check.DefineLabel();
        check.MarkLabel(start);
        check.LoadArgument(0);
        check.OpCode(extend);
        check.LoadConstantI4(32);
        check.OpCode(ILOpCode.Shl);
        check.OpCode(convert);
        check.Call(target);
        check.StoreLocal(0);
        check.Branch(ILOpCode.Leave_s, done);
        check.MarkLabel(handler);
        check.OpCode(ILOpCode.Pop);
        check.LoadConstantI4(37);
        check.StoreLocal(0);
        check.Branch(ILOpCode.Leave_s, done);
        check.MarkLabel(done);
        check.LoadLocal(0);
        flow.AddCatchRegion(start, handler, handler, done, overflow);
        Define(prefix + "NarrowOverflow", check, true);
    }
}

var pe = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(metadata),
    bodies, deterministicIdProvider: _ => new BlobContentId(mvid, 0));
var output = new BlobBuilder();
pe.Serialize(output);
byte[] image = output.ToArray();
File.WriteAllBytes("NativeOps.dll", image);
Sites.Write(image);
var cases = Assembly.Load(image).GetType("NativeOps", true)!;
using var writer = new StreamWriter("cases.tsv");
foreach (string name in names)
{
    var invoke = cases.GetMethod(name)!.CreateDelegate<Func<int, int>>();
    var results = new[] { 0, 1, -1, int.MinValue, int.MaxValue }.Select(invoke).ToArray();
    if (IntPtr.Size == 8 && name.EndsWith("NarrowOverflow", StringComparison.Ordinal) &&
        !results.SequenceEqual(new[] { 0, 37, 37, 37, 37 })) throw new InvalidDataException(name);
    writer.WriteLine($"NativeOps\t{name}\t{string.Join("\t", results)}");
}
Console.WriteLine($"{Environment.Version} {names.Count}");
