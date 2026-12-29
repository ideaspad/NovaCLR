using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.Loader;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
var mode = args.SingleOrDefault() ?? "facade";
bool reject = mode is "assembly" or "key" or "version" or "flags" or "culture" or "namespace" or "parent";
if (!reject && mode is not ("facade" or "corelib")) throw new ArgumentException(nameof(mode));
var metadata = new MetadataBuilder();
var bodies = new BlobBuilder();
var stream = new MethodBodyStreamEncoder(bodies);
StringHandle Text(string value) => metadata.GetOrAddString(value);
BlobHandle Blob(params byte[] bytes) => metadata.GetOrAddBlob(bytes);
var wrappers = new List<string>();

var assemblyName = reject ? "Rejected_" + mode : "Storage";
metadata.AddModule(0, Text("Storage.dll"), metadata.GetOrAddGuid(Guid.NewGuid()), default, default);
metadata.AddAssembly(Text(assemblyName), new Version(1, 0, 0, 0), default, default, 0, 0);
var facade = Assembly.GetExecutingAssembly().GetReferencedAssemblies()
    .Single(a => a.Name == "System.Runtime");
var core = typeof(object).Assembly.GetName();
var reference = mode == "facade" ? facade : core;
var version = mode == "version" ? new Version(10, 0, 0, 1) : reference.Version!;
var culture = mode == "culture" ? Text("en-US") : default;
bool fullKey = mode is not ("facade" or "key");
var key = fullKey ? core.GetPublicKey()! : facade.GetPublicKeyToken()!;
AssemblyFlags flags = fullKey ? AssemblyFlags.PublicKey : 0;
if (mode == "flags") flags |= AssemblyFlags.Retargetable;
var referenceName = mode == "assembly" ? "Other.CoreLibrary" : reference.Name!;
var runtime = metadata.AddAssemblyReference(Text(referenceName), version, culture, Blob(key), flags, default);
var root = metadata.AddTypeReference(runtime, Text(mode == "namespace" ? "Other" : "System"),
    Text(mode == "parent" ? "StringComparer" : "Object"));
var cellBase = root;
if (mode == "corelib")
{
    // The method owner uses a full public key. The generic type uses the
    // corresponding token reference to the same .NET 10 definition.
    var shortRef = metadata.AddAssemblyReference(Text(core.Name!), core.Version!, default,
        Blob(core.GetPublicKeyToken()!), 0, default);
    cellBase = metadata.AddTypeReference(shortRef, Text("System"), Text("Object"));
}
var firstField = MetadataTokens.FieldDefinitionHandle(1);
var firstMethod = MetadataTokens.MethodDefinitionHandle(1);
const TypeAttributes container = TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed;
metadata.AddTypeDefinition(0, default, Text("<Module>"), default, firstField, firstMethod);
var cell = metadata.AddTypeDefinition(container, default, Text("Cell`1"), cellBase, firstField, firstMethod);
metadata.AddTypeDefinition(container, default, Text("StorageCases"), root,
    MetadataTokens.FieldDefinitionHandle(2), MetadataTokens.MethodDefinitionHandle(2));

MethodDefinitionHandle Method(string name, BlobHandle signature, Action<InstructionEncoder> body,
                              int arity = 0, StandaloneSignatureHandle locals = default)
{
    var il = new InstructionEncoder(new BlobBuilder());
    body(il);
    il.OpCode(ILOpCode.Ret);
    int offset = stream.AddMethodBody(il, maxStack: 4, localVariablesSignature: locals);
    var method = metadata.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static,
        MethodImplAttributes.NoInlining, Text(name), signature, offset, MetadataTokens.ParameterHandle(1));
    for (int i = 0; i < arity; ++i) metadata.AddGenericParameter(method, 0, Text($"T{i}"), i);
    return method;
}

const byte word = 0x08, typeVar = 0x13, methodVar = 0x1e;
void Entry(string name, Action<InstructionEncoder> body)
{
    wrappers.Add(name);
    Method(name, Blob(0, 1, word, word), body);
}

// Cell<T>.Select<U>(T,U) returns !!0. GenericParam rows follow coded owner order.
var fieldName = Text("State");
var fieldSig = Blob(0x06, word);
metadata.AddFieldDefinition(FieldAttributes.Public | FieldAttributes.Static, fieldName, fieldSig);
var selectSig = Blob(0x10, 1, 2, methodVar, 0, typeVar, 0, methodVar, 0);
Method("Select", selectSig, il => il.LoadArgument(1), 1);
metadata.AddGenericParameter(cell, 0, Text("T"), 0);

// Supply the I4 stack value directly. Roslyn would insert conversions before
// the call and obscure which individual frame boundary lost a storage tag.
var localSig = metadata.AddStandaloneSignature(Blob(0x07, 1, methodVar, 0));
var enter = Method("Enter", Blob(0x10, 1, 1, word, methodVar, 0), il => il.LoadArgument(0), 1);
var result = Method("Return", Blob(0x10, 1, 1, methodVar, 0, word), il => il.LoadArgument(0), 1);
var store = Method("Store", Blob(0x10, 1, 2, word, methodVar, 0, word), il =>
{
    il.LoadArgument(1);
    il.StoreArgument(0);
    il.LoadArgument(0);
}, 1);
var local = Method("Local", Blob(0x10, 1, 1, word, word), il =>
{
    il.LoadArgument(0);
    il.StoreLocal(0);
    il.LoadLocal(0);
}, 1, localSig);
var identity = Method("Identity", Blob(0x10, 1, 1, methodVar, 0, methodVar, 0), il => il.LoadArgument(0), 1);

// Relay<A,B>(a,b) => Cell<B>.Select<A>(b,a).
byte cellToken = checked((byte)CodedIndex.TypeDefOrRef(cell));
var openCell = metadata.AddTypeSpecification(Blob(0x15, 0x12, cellToken, 1, methodVar, 1));
var select = metadata.AddMemberReference(openCell, Text("Select"), selectSig);
var swap = metadata.AddMethodSpecification(select, Blob(0x0a, 1, methodVar, 0));
var relay = Method("Relay", Blob(0x10, 2, 2, methodVar, 0, methodVar, 0, methodVar, 1), il =>
{
    il.LoadArgument(1);
    il.LoadArgument(0);
    il.Call(swap);
}, 2);

(string Name, byte Tag)[] small = [("Boolean", 2), ("Char", 3), ("SByte", 4), ("Byte", 5),
    ("Int16", 6), ("UInt16", 7), ("Int32", 8), ("UInt32", 9)];
(string Name, byte Tag, ILOpCode Convert)[] wide = [
    ("Int64", 10, ILOpCode.Conv_i8), ("UInt64", 11, ILOpCode.Conv_u8),
    ("Single", 12, ILOpCode.Conv_r4), ("Double", 13, ILOpCode.Conv_r8),
    ("IntPtr", 24, ILOpCode.Conv_i), ("UIntPtr", 25, ILOpCode.Conv_u)];
foreach (var (type, tag) in small)
foreach (var (name, target) in new[] { ("Enter", enter), ("Return", result), ("Store", store),
                                       ("Local", local), ("Identity", identity) })
{
    Entry(name + type, il =>
    {
        if (target == store) il.LoadConstantI4(0);
        il.LoadArgument(0);
        il.Call(metadata.AddMethodSpecification(target, Blob(0x0a, 1, tag)));
    });
}
foreach (var (type, tag, convert) in wide)
{
    Entry("Identity" + type, il =>
    {
        il.LoadArgument(0);
        if (tag is 12 or 13)
        {
            il.LoadConstantI4(0x00ffffff);
            il.OpCode(ILOpCode.And);
        }
        il.OpCode(convert);
        // A low-word-only comparison cannot catch truncation to I4.
        bool high = tag is 10 or 11 || (tag is 24 or 25 && IntPtr.Size == 8);
        if (high)
        {
            il.LoadConstantI4(32);
            il.OpCode(ILOpCode.Shl);
        }
        il.Call(metadata.AddMethodSpecification(identity, Blob(0x0a, 1, tag)));
        if (high)
        {
            il.LoadConstantI4(32);
            il.OpCode(ILOpCode.Shr_un);
        }
        il.OpCode(ILOpCode.Conv_i4);
    });
}

var ab = metadata.AddMethodSpecification(relay, Blob(0x0a, 2, 4, 5));
var ba = metadata.AddMethodSpecification(relay, Blob(0x0a, 2, 5, 4));
var fields = small.Select(t => t.Tag).Concat(wide.Select(t => t.Tag)).Select(tag =>
{
    var owner = metadata.AddTypeSpecification(Blob(0x15, 0x12, cellToken, 1, tag));
    return metadata.AddMemberReference(owner, fieldName, fieldSig);
}).ToArray();
foreach (var reverse in new[] { false, true })
{
    Entry(reverse ? "Reverse" : "Forward", il =>
    {
        foreach (var target in reverse ? new[] { ba, ab } : new[] { ab, ba })
        {
            il.LoadArgument(0);
            il.LoadConstantI4(0);
            il.Call(target);
        }
        il.OpCode(ILOpCode.Sub);
    });
    if (reverse) Array.Reverse(fields);
    Entry(reverse ? "ReverseState" : "ForwardState", il =>
    {
        for (int i = 0; i < fields.Length; ++i)
        {
            il.LoadConstantI4(i + 1);
            il.OpCode(ILOpCode.Stsfld);
            il.Token(fields[i]);
        }
        il.LoadArgument(0);
        foreach (var slot in fields)
        {
            il.OpCode(ILOpCode.Ldsfld);
            il.Token(slot);
            il.OpCode(ILOpCode.Add);
        }
    });
}

var pe = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(),
    new MetadataRootBuilder(metadata), bodies);
var bytes = new BlobBuilder();
pe.Serialize(bytes);
File.WriteAllBytes("Storage.dll", bytes.ToArray());
if (reject)
{
    // The negative fixtures test NovaCLR's identity policy. No CLR execution.
    Console.WriteLine($"generated {mode}");
    return;
}
var methods = AssemblyLoadContext.Default.LoadFromAssemblyPath(Path.GetFullPath("Storage.dll"))
    .GetType("StorageCases", true)!;
int[] inputs = [int.MinValue, -65537, -129, -128, -1, 0, 1, 2, 127, 128, 255, 256,
                65535, 65536, int.MaxValue];
using var output = File.CreateText("cases.txt");
foreach (var name in wrappers)
{
    var invoke = methods.GetMethod(name)!.CreateDelegate<Func<int, int>>();
    output.Write(name);
    foreach (int x in inputs) output.Write($" {x} {invoke(x)}");
    output.WriteLine();
}
Console.WriteLine($"{Environment.Version} methods={wrappers.Count} inputs={inputs.Length}");
