using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.Major != 10)
    throw new InvalidOperationException("Expected a .NET 10 reference");

// The only difference between Countdown and Plain is the prefix and the
// self-reference. ldnull/pop routes both methods through the typed interpreter.
const string Step = "14 26 02 2D 02 03 2A 02 17 59 03 ";
const string Pair = "0002080808";
const string Procedure = "0002010808";
const string Unary = "00010808";
const string Wide = "00020A080A";
const string WideStep = Step + "21 0300000001000000 58 "; // add 2^32 + 3
const string High = "1F20 63 69 2A"; // shift right 32, return the high word
var methods = new (string Name, string Sig, string Code)[] {
    ("Countdown", Pair, Step + "17 58 FE14 28 01000006 2A"),
    ("Plain", Pair, Step + "17 58 28 02000006 2A"),
    ("MutualA", Pair, Step + "17 58 FE14 28 04000006 2A"),
    ("MutualB", Pair, Step + "19 58 FE14 28 03000006 2A"),
    ("Divide", Pair, "02 03 5B 2A"),
    ("Forward", Pair, "03 02 FE14 28 05000006 2A"),
    // At zero, evaluate 1 / arg.1 before returning void.
    ("VoidLoop", Procedure, "02 2D 05 17 03 5B 26 2A 02 17 59 03 FE14 28 07000006 2A"),
    ("VoidDriver", Pair, "02 03 28 07000006 03 2A"),
    ("One", Unary, "02 1D 61 2A"),
    ("Narrow", Pair, "03 FE14 28 09000006 2A"),
    // Either return arg.0 directly or tail-call Divide(arg.0, 1).
    ("SharedRet", Pair, "02 03 2D 08 17 FE14 28 05000006 2A"),
    ("IndirectLoop", Pair, Step + "18 58 FE06 0C000006 FE14 29 01000011 2A"),
    ("IndirectDivide", Pair, "03 02 FE06 05000006 FE14 29 01000011 2A"),
    ("WideLoop", Wide, WideStep + "FE14 28 0E000006 2A"),
    ("WidePlain", Wide, WideStep + "28 0F000006 2A"),
    ("WideDriver", Pair, "02 03 6A 28 0E000006 " + High),
    ("WideDepth", Pair, "02 03 6A 28 0F000006 " + High),
    ("DoubleLoop", "00020D080D", Step + "23 000000000000F83F 58 FE14 28 12000006 2A"),
    ("DoubleDriver", Pair, "02 03 6C 28 12000006 69 2A"),
    ("SingleLoop", "00020C080C", Step + "22 0000003F 58 FE14 28 14000006 2A"),
    ("SingleDriver", Pair, "02 03 6B 28 14000006 69 2A"),
    ("IndirectWideLoop", Wide, WideStep + "FE06 16000006 FE14 29 02000011 2A"),
    ("IndirectWide", Pair, "02 03 6A 28 16000006 " + High),
    ("HighWord", "0001080A", "02 " + High),
    ("ToHighWord", Pair, "03 6A FE14 28 18000006 2A")
};
var bad = new (string Name, string Code)[] {
    ("ExtraStack", "16 02 03 FE14 28 05000006 2A"),
    ("Interrupted", "02 03 FE14 28 05000006 00 2A"),
    ("JumpInside", "02 03 2B 02 FE14 28 05000006 2A"),
    ("WrongReturn", "02 03 FE14 28 07000006 2A"),
    ("IndirectMismatch", "02 03 FE06 09000006 FE14 29 01000011 2A"),
    ("WrongWideArg", "03 6C FE14 28 18000006 2A"),
    ("WrongWideReturn", "02 03 6A FE14 28 0E000006 2A"),
    ("WrongWidePointer", "03 6A FE06 18000006 FE14 29 03000011 2A")
};

static byte[] Bytes(string hex) => Convert.FromHexString(hex.Replace(" ", ""));

byte[] Generate(bool includeInvalid)
{
    string name = includeInvalid ? "TailInvalid" : "TailExec";
    var id = new Guid(includeInvalid ? "2a79f3aa-c8f4-429c-aad2-c3ea960ac26b"
                                     : "c4874821-a90a-43d4-9775-a63b711653c0");
    var md = new MetadataBuilder();
    var bodies = new BlobBuilder();
    var encoder = new MethodBodyStreamEncoder(bodies);
    StringHandle Name(string text) => md.GetOrAddString(text);
    md.AddModule(0, Name(name + ".dll"), md.GetOrAddGuid(id), default, default);
    md.AddAssembly(Name(name), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
    var runtime = Assembly.GetExecutingAssembly().GetReferencedAssemblies().Single(a => a.Name == "System.Runtime");
    var runtimeRef = md.AddAssemblyReference(Name(runtime.Name!), runtime.Version!, default,
        md.GetOrAddBlob(runtime.GetPublicKeyToken()!), 0, default);
    var root = md.AddTypeReference(runtimeRef, Name("System"), Name("Object"));
    md.AddStandaloneSignature(md.GetOrAddBlob(Bytes(Pair)));
    md.AddStandaloneSignature(md.GetOrAddBlob(Bytes(Wide)));
    md.AddStandaloneSignature(md.GetOrAddBlob(Bytes("0001080B"))); // UInt64, not HighWord's Int64
    var firstField = MetadataTokens.FieldDefinitionHandle(1);
    var firstMethod = MetadataTokens.MethodDefinitionHandle(1);
    md.AddTypeDefinition(0, default, Name("<Module>"), default, firstField, firstMethod);
    md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
        default, Name("TailCases"), root, firstField, firstMethod);
    void Add(string method, string signature, string code)
    {
        var il = new BlobBuilder();
        il.WriteBytes(Bytes(code));
        int offset = encoder.AddMethodBody(new InstructionEncoder(il), 4);
        md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static,
            MethodImplAttributes.IL, Name(method), md.GetOrAddBlob(Bytes(signature)), offset,
            MetadataTokens.ParameterHandle(1));
    }
    foreach (var method in methods)
        Add(method.Name, method.Sig, method.Code);
    if (includeInvalid)
        foreach (var method in bad)
            Add(method.Name, Pair, method.Code);
    var builder = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(md),
        bodies, deterministicIdProvider: _ => new BlobContentId(id, 0));
    var output = new BlobBuilder();
    builder.Serialize(output);
    var bytes = output.ToArray();
    File.WriteAllBytes(name + ".dll", bytes);
    return bytes;
}

Generate(true); // Never run malformed methods in the reference process.
var type = Assembly.Load(Generate(false)).GetType("TailCases", true)!;
for (int i = 0; i < methods.Length; ++i)
{
    var method = type.GetMethod(methods[i].Name)!;
    var code = method.GetMethodBody()!.GetILAsByteArray()!;
    if (method.MetadataToken != 0x06000001 + i || !code.SequenceEqual(Bytes(methods[i].Code)))
        throw new InvalidDataException(method.Name);
    Console.WriteLine($"{method.Name} {method.MetadataToken:X8} {Convert.ToHexString(code)}");
}

using var results = new StreamWriter("reference.tsv");
void Probe(string name, int a, int b, int expected)
{
    int actual = type.GetMethod(name)!.CreateDelegate<Func<int, int, int>>()(a, b);
    if (actual != expected)
        throw new InvalidDataException($"{name}({a}, {b}) returned {actual}, expected {expected}");
    results.WriteLine($"{name}\t{a}\t{b}\t{actual}");
}
foreach (int n in new[] { 0, 1, 63, 64, 4096, 90908, 90909 })
    Probe("Countdown", n, int.MaxValue - 17, unchecked(int.MaxValue - 17 + n));
foreach (int n in new[] { 0, 1, 63, 64 })
    Probe("Plain", n, -9, n - 9);
foreach (int n in new[] { 64, 4097 })
{
    Probe("MutualA", n, 5, 5 + 2 * n - (n & 1));
    Probe("MutualB", n, 5, 5 + 2 * n + (n & 1));
}
Probe("Forward", 3, -42, -14);
Probe("VoidDriver", 4096, 27, 27);
Probe("Narrow", 99, 20, 19);
Probe("SharedRet", 13, 0, 13);
Probe("SharedRet", 13, 1, 13);
foreach (int n in new[] { 0, 1, 64, 4096, 65536 })
    Probe("IndirectLoop", n, -12, -12 + 2 * n);
Probe("IndirectDivide", -3, 36, -12);
foreach (int n in new[] { 0, 1, 63, 64, 4096, 90907, 90908, 90909 })
    Probe("WideDriver", n, -7, (int)((-7L + n * 0x100000003L) >> 32));
foreach (int n in new[] { 0, 1, 62, 63 })
    Probe("WideDepth", n, -7, (int)((-7L + n * 0x100000003L) >> 32));
foreach (int n in new[] { 0, 1, 64, 4097, 65536 })
{
    Probe("DoubleDriver", n, -11, (int)(-11 + n * 1.5));
    Probe("SingleDriver", n, 3, (int)(3 + n * 0.5f));
    Probe("IndirectWide", n, -7, (int)((-7L + n * 0x100000003L) >> 32));
}
Probe("ToHighWord", 0, int.MinValue, -1);
Probe("ToHighWord", 1, int.MaxValue, 0);
// Require Double precision above 2^24 and Single rounding at a half-ULP.
Probe("DoubleDriver", 3, 16777217, 16777221);
Probe("SingleDriver", 3, 8388608, 8388608);
foreach (int n in new[] { 83332, 83333 })
    Probe("IndirectWide", n, -7, (int)((-7L + n * 0x100000003L) >> 32));
foreach (var (name, a, b) in new[] { ("Forward", 0, 42), ("VoidDriver", 256, 0), ("IndirectDivide", 0, 37) })
{
    try
    {
        Probe(name, a, b, 0);
        throw new InvalidDataException($"Missing divide by zero in {name}");
    }
    catch (DivideByZeroException)
    {
        Console.WriteLine($"{name} System.DivideByZeroException");
    }
}
Console.WriteLine($".NET {Environment.Version} tail reference OK");
