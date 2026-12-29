using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.Major != 10 || !BitConverter.IsLittleEndian)
    throw new InvalidOperationException("Requires a little-endian .NET 10 reference");

var metadata = new MetadataBuilder();
var bodies = new BlobBuilder();
var stream = new MethodBodyStreamEncoder(bodies);
var mvid = new Guid("a7ceb3af-212b-44d5-92ae-692b6f1e3913");
StringHandle Name(string value) => metadata.GetOrAddString(value);
metadata.AddModule(0, Name("BlockExec.dll"), metadata.GetOrAddGuid(mvid), default, default);
metadata.AddAssembly(Name("BlockExec"), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
var runtime = Assembly.GetExecutingAssembly().GetReferencedAssemblies().Single(a => a.Name == "System.Runtime");
var reference = metadata.AddAssemblyReference(Name(runtime.Name!), runtime.Version!, default,
    metadata.GetOrAddBlob(runtime.GetPublicKeyToken()!), 0, default);
var objectType = metadata.AddTypeReference(reference, Name("System"), Name("Object"));
var firstField = MetadataTokens.FieldDefinitionHandle(1);
var firstMethod = MetadataTokens.MethodDefinitionHandle(1);
metadata.AddTypeDefinition(0, default, Name("<Module>"), default, firstField, firstMethod);
metadata.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
    default, Name("BlockCases"), objectType, firstField, firstMethod);
var signature = metadata.GetOrAddBlob(new byte[] { 0, 1, 8, 8 });
var localPair = metadata.AddStandaloneSignature(metadata.GetOrAddBlob(new byte[] { 7, 2, 8, 8 }));
var entries = new List<(string Name, byte[] IL, int[] Inputs, Func<int, int> Expected)>();
int[] words = [0x12345678, -1, 0x0180ff01, int.MinValue, 0];
int[] lengths = [8, 12, 17, 129, 259];

void Method(string name, string code, Func<int, int> expected, bool byRef = false, bool dynamicLength = false)
{
    byte[] bytes = Convert.FromHexString(code.Replace(" ", "") + "2A");
    var builder = new BlobBuilder();
    builder.WriteBytes(bytes);
    int offset = stream.AddMethodBody(new InstructionEncoder(builder), 5,
        byRef ? localPair : default, MethodBodyAttributes.InitLocals, !byRef);
    metadata.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static,
        MethodImplAttributes.IL, Name(name), signature, offset, MetadataTokens.ParameterHandle(1));
    entries.Add((name, bytes, dynamicLength ? lengths : words, expected));
}

// Each body ends in ret. Use explicit encodings so the prefixes and offsets
// are stable across SDKs. All allocations consume the sole stack operand.
const string Alloc8 = "1E E0 FE0F ";           // ldc.i4.8 conv.u localloc
const string AllocDynamic = "02 E0 FE0F ";    // ldarg.0 conv.u localloc
const string AllocWide = "02 6A E0 FE0F ";    // ldarg.0 conv.i8 conv.u localloc
const string VolatileFirst = "FE13 FE12 01 ";
const string UnalignedFirst = "FE12 01 FE13 ";
const string SeedLocal = "20 10325476 0A ";  // V_0 = 0x76543210
static int Broadcast(int x) => unchecked((x & 255) * 0x01010101);

// dup ldarg.0 stind.i4 ldind.i4
Method("StackWord", Alloc8 + "25 02 54 4A", x => x);
// Clear four bytes, store at p + 3 - 1 and read back the whole word at p.
Method("StackByte", AllocDynamic + "25 16 54 25 19 58 17 59 02 52 4A",
    x => (x & 255) << 16, dynamicLength: true);
// stind.i1 truncates 259 and ldind.u1 zero-extends 129.
Method("StackWide", AllocWide + "25 02 52 47", x => x & 255, dynamicLength: true);
// dup ldarg.0 ldc.i4.4 initblk ldind.i4
Method("Fill", Alloc8 + "25 02 1A FE18 4A", Broadcast);
// Copy from the integer argument into stack storage.
Method("CopyIn", Alloc8 + "25 0F00 1A FE17 4A", x => x);
// Write p+4, copy [p+4,p+8) into [p,p+4), then load from p.
Method("CopyStack", Alloc8 + "25 1A 58 02 54 25 25 1A 58 1A FE17 4A", x => x);
// Deliberately misalign the destination and use both legal prefix orders.
Method("PrefixFill", Alloc8 + "17 58 25 02 1A " + VolatileFirst +
    "FE18 " + UnalignedFirst + "4A", Broadcast);
Method("PrefixCopy", Alloc8 + "17 58 25 0F00 1A " + UnalignedFirst +
    "FE17 " + VolatileFirst + "4A", x => x);
// Use integer locals so partial stores must preserve the untouched bytes.
Method("LocalCopy", SeedLocal + "02 0B 1200 1201 18 FE17 06",
    x => 0x76540000 | (x & 65535), byRef: true);
Method("LocalFill", SeedLocal + "1200 02 19 FE18 06",
    x => 0x76000000 | (Broadcast(x) & 0x00ffffff), byRef: true);

var pe = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(metadata),
    bodies, deterministicIdProvider: _ => new BlobContentId(mvid, 0));
var output = new BlobBuilder();
pe.Serialize(output);
byte[] image = output.ToArray();
File.WriteAllBytes("BlockExec.dll", image);
var cases = Assembly.Load(image).GetType("BlockCases", true)!;
using var writer = new StreamWriter("blocks.txt");
foreach (var entry in entries)
{
    var method = cases.GetMethod(entry.Name)!;
    byte[] il = method.GetMethodBody()!.GetILAsByteArray()!;
    if (!il.SequenceEqual(entry.IL))
        throw new InvalidDataException($"Unexpected IL for {entry.Name}");
    Console.WriteLine($"{entry.Name} 0x{method.MetadataToken:X8} {Convert.ToHexString(il)}");
    var invoke = method.CreateDelegate<Func<int, int>>();
    writer.Write(entry.Name);
    foreach (int input in entry.Inputs)
    {
        int value = invoke(input);
        int expected = entry.Expected(input);
        if (value != expected)
            throw new InvalidDataException($"{entry.Name}({input}) returned {value}, expected {expected}");
        writer.Write($" {input} {value}");
    }
    writer.WriteLine();
}
Console.WriteLine($"{Environment.Version} {entries.Count}");

// Compile these bodies with Roslyn instead of constructing their IL. In
// particular, conv.u and the native-width product precede dynamic localloc.
using var stackWriter = new StreamWriter("stack.txt");
int[] sizes = [0, 1, 2, 7, 257];
int[] nonempty = [1, 2, 7, 32, 257];
void Probe(Func<int, int> call, int[] inputs, Func<int, int> expected)
{
    var method = call.Method;
    byte[] il = method.GetMethodBody()!.GetILAsByteArray()!;
    Console.WriteLine($"{method.Name} 0x{method.MetadataToken:X8} {Convert.ToHexString(il)}");
    stackWriter.Write(method.Name);
    foreach (int input in inputs)
    {
        int value = call(input);
        if (value != expected(input))
            throw new InvalidDataException($"{method.Name}({input}) returned {value}");
        stackWriter.Write($" {input} {value}");
    }
    stackWriter.WriteLine();
}
Probe(StackCases.Dynamic, sizes, x => x switch { 0 => -1, 1 => 14, _ => 8 * x + 5 });
Probe(StackCases.Nested, sizes, x => 512 + x);
Probe(StackCases.ReadOnly, sizes, x => x);
Probe(StackCases.View, sizes, x => 11 * x);
Probe(StackCases.Interior, nonempty, x => 11 * x);
Probe(StackCases.Pointer, nonempty, x => x + 5);
