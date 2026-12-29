using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

bool denied = args.SequenceEqual(["--deny"]);
if (!denied && args.Length != 0) throw new ArgumentException();
var md = new MetadataBuilder();
var code = new BlobBuilder();
var bodies = new MethodBodyStreamEncoder(code);
var id = new Guid(denied ? "83e4fee8-ce67-495d-98a3-13796739d264" : "07824d0d-72f1-438b-aa28-b4cd76518876");
StringHandle Name(string name) => md.GetOrAddString(name);
BlobHandle Sig(params byte[] bytes) => md.GetOrAddBlob(bytes);
md.AddModule(0, Name("BaseRefs.dll"), md.GetOrAddGuid(id), default, default);
md.AddAssembly(Name("BaseRefs"), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
var runtime = md.AddAssemblyReference(Name("System.Runtime"), new Version(10, 0, 0, 0), default,
    md.GetOrAddBlob(Convert.FromHexString("B03F5F7F11D50A3A")), 0, default);
md.AddTypeDefinition(0, default, Name("<Module>"), default, MetadataTokens.FieldDefinitionHandle(1),
    MetadataTokens.MethodDefinitionHandle(1));
var names = new[] { "ValueType", "Enum" };
for (int i = 0; i < names.Length; ++i)
{
    var type = md.AddTypeReference(runtime, Name("System"), Name(names[i]));
    var ctor = md.AddMemberReference(type, Name(".ctor"), Sig(0x20, 0, 1));
    var flags = TypeAttributes.Public | TypeAttributes.Sealed;
    if (i == 0) flags |= TypeAttributes.SequentialLayout;
    var self = md.AddTypeDefinition(flags, default, Name(names[i] + "Base"), type,
        MetadataTokens.FieldDefinitionHandle(i + 1), MetadataTokens.MethodDefinitionHandle(i + 1));
    // An enum cannot declare methods. A nested helper still has family access.
    // The rejection image uses unrelated top-level helpers for both paths.
    if (i == 1 || denied)
    {
        var visibility = denied ? TypeAttributes.Public : TypeAttributes.NestedPublic;
        var holder = md.AddTypeDefinition(visibility | TypeAttributes.Abstract | TypeAttributes.Sealed,
            default, Name(i == 0 ? "Outside" : "Inside"), md.AddTypeReference(runtime, Name("System"), Name("Object")),
            MetadataTokens.FieldDefinitionHandle(i + 2), MetadataTokens.MethodDefinitionHandle(i + 1));
        if (!denied) md.AddNestedType(holder, self);
    }
    var fieldFlags = FieldAttributes.Public;
    if (i != 0) fieldFlags |= FieldAttributes.SpecialName | FieldAttributes.RTSpecialName;
    var field = md.AddFieldDefinition(fieldFlags, Name(i == 0 ? "Payload" : "value__"), Sig(6, 8));
    var locals = md.AddStandaloneSignature(Sig(7, 1, 0x11, (byte)CodedIndex.TypeDefOrRef(self)));
    var il = new InstructionEncoder(new BlobBuilder());
    if (i == 0)
    {
        il.LoadLocalAddress(0);
        il.LoadArgument(0);
        il.OpCode(ILOpCode.Stfld);
        il.Token(field);
        il.LoadLocal(0);
    }
    else il.LoadArgument(0);
    il.OpCode(ILOpCode.Box);
    il.Token(self);
    il.OpCode(ILOpCode.Dup);
    il.Call(ctor);
    il.OpCode(ILOpCode.Unbox_any);
    il.Token(self);
    if (i == 0)
    {
        il.StoreLocal(0);
        il.LoadLocalAddress(0);
        il.OpCode(ILOpCode.Ldfld);
        il.Token(field);
    }
    il.OpCode(ILOpCode.Ret);
    md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
        Name("Exercise"), Sig(0, 1, 8, 8), bodies.AddMethodBody(il, 2, locals, MethodBodyAttributes.InitLocals),
        MetadataTokens.ParameterHandle(1));
}
var pe = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(md),
    code, deterministicIdProvider: _ => new BlobContentId(id, 0));
var output = new BlobBuilder();
pe.Serialize(output);
byte[] image = output.ToArray();
File.WriteAllBytes("BaseRefs.dll", image);
var assembly = Assembly.Load(image);
string[] owners = denied ? ["Outside", "Inside"] : ["ValueTypeBase", "EnumBase+Inside"];
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
using var cases = new StreamWriter("cases.tsv");
using var sites = new StreamWriter("sites.tsv");
for (int i = 0; i < names.Length; i++)
{
    var method = assembly.GetType(owners[i], true)!.GetMethod("Exercise")!;
    var bytes = method.GetMethodBody()!.GetILAsByteArray()!;
    int offset = i == 0 ? 15 : 7;
    int token = System.Buffers.Binary.BinaryPrimitives.ReadInt32LittleEndian(bytes.AsSpan(offset + 1));
    var target = (ConstructorInfo)method.Module.ResolveMethod(token)!;
    if (bytes[offset] != 0x28 || token != 0x0a000001 + i || method.MetadataToken != 0x06000001 + i ||
        target.DeclaringType != (i == 0 ? typeof(ValueType) : typeof(Enum)) ||
        target.Name != ".ctor" || !target.IsFamily || target.IsStatic || target.GetParameters().Length != 0)
        throw new InvalidDataException("incorrect direct base binding");
    var invoke = method.CreateDelegate<Func<int, int>>();
    foreach (int input in inputs)
    {
        try
        {
            if (invoke(input) != input || denied) throw new InvalidDataException(owners[i]);
        }
        catch (MethodAccessException) when (denied) { }
    }
    string entry = owners[i] + "::Exercise";
    cases.Write($"{owners[i]}\tExercise\t{string.Join("\t", inputs)}\n");
    sites.Write($"{entry}\tIL_{offset:X4}\t28\t{token:X8}\t{entry}\t{method.MetadataToken:X8}\n");
}
Console.WriteLine($"{Environment.Version} 2 {(denied ? "rejected" : "accepted")}");
