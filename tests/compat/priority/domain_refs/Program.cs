using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.Loader;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
CultureInfo.CurrentUICulture = CultureInfo.InvariantCulture;
const string owner = "DomainRefs";
var md = new MetadataBuilder();
var code = new BlobBuilder();
var bodies = new MethodBodyStreamEncoder(code);
var id = new Guid("36957c14-08d9-4954-a3d6-f0503c25e68a");
StringHandle Name(string value) => md.GetOrAddString(value);
md.AddModule(0, Name(owner + ".dll"), md.GetOrAddGuid(id), default, default);
md.AddAssembly(Name(owner), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
AssemblyReferenceHandle Framework(string name) => md.AddAssemblyReference(Name(name),
    new Version(10, 0, 0, 0), default, md.GetOrAddBlob(Convert.FromHexString("B03F5F7F11D50A3A")), 0, default);
var runtime = Framework("System.Runtime");
var loader = Framework("System.Runtime.Loader");
var obj = md.AddTypeReference(runtime, Name("System"), Name("Object"));
var domain = md.AddTypeReference(runtime, Name("System"), Name("AppDomain"));
var context = md.AddTypeReference(loader, Name("System.Runtime.Loader"), Name("AssemblyLoadContext"));
var text = md.AddTypeReference(runtime, Name("System"), Name("String"));
var comparison = md.AddTypeReference(runtime, Name("System"), Name("StringComparison"));
var firstField = MetadataTokens.FieldDefinitionHandle(1);
var firstMethod = MetadataTokens.MethodDefinitionHandle(1);
md.AddTypeDefinition(0, default, Name("<Module>"), default, firstField, firstMethod);
md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
    default, Name(owner), obj, firstField, firstMethod);
byte Enc(TypeReferenceHandle type) => checked((byte)CodedIndex.TypeDefOrRef(type));
MemberReferenceHandle Ref(EntityHandle type, string name, params byte[] sig) =>
    md.AddMemberReference(type, Name(name), md.GetOrAddBlob(sig));
var domainText = Ref(domain, "ToString", 0x20, 0, 0x0e);
var contextText = Ref(context, "ToString", 0x20, 0, 0x0e);
var objectText = Ref(obj, "ToString", 0x20, 0, 0x0e);
var current = Ref(domain, "get_CurrentDomain", 0, 0, 0x12, Enc(domain));
var defaultContext = Ref(context, "get_Default", 0, 0, 0x12, Enc(context));
var contains = Ref(text, "Contains", 0x20, 2, 2, 0x0e, 0x11, Enc(comparison));

// Compare each exact override reference with the Object slot emitted by C#.
// The domain's friendly name and the context's numeric ID are host-specific.
var entries = new List<(string Name, MemberReferenceHandle Target, Type DeclaringType)>();
void Add(string name, MemberReferenceHandle getter, MemberReferenceHandle target, Type type, string fragment)
{
    var il = new InstructionEncoder(new BlobBuilder());
    il.Call(getter);
    il.OpCode(ILOpCode.Callvirt);
    il.Token(target);
    il.LoadString(md.GetOrAddUserString(fragment));
    il.LoadConstantI4((int)StringComparison.Ordinal);
    il.OpCode(ILOpCode.Callvirt);
    il.Token(contains);
    il.LoadArgument(0);
    il.OpCode(ILOpCode.Xor);
    il.OpCode(ILOpCode.Ret);
    md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
        Name(name), md.GetOrAddBlob(new byte[] { 0, 1, 8, 8 }),
        bodies.AddMethodBody(il, 3), MetadataTokens.ParameterHandle(1));
    entries.Add((name, target, type));
}
const string domainFragment = "There are no context policies.";
const string contextFragment = "\"Default\" System.Runtime.Loader.DefaultAssemblyLoadContext #";
Add("Domain", current, domainText, typeof(AppDomain), domainFragment);
Add("Context", defaultContext, contextText, typeof(AssemblyLoadContext), contextFragment);
Add("DomainSlot", current, objectText, typeof(object), domainFragment);
Add("ContextSlot", defaultContext, objectText, typeof(object), contextFragment);
var pe = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(md),
    code, deterministicIdProvider: _ => new BlobContentId(id, 0));
var output = new BlobBuilder();
pe.Serialize(output);
byte[] image = output.ToArray();
File.WriteAllBytes(owner + ".dll", image);
var fixture = Assembly.Load(image).GetType(owner, true)!;
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
var cases = new List<string>();
var sites = new List<string>();
foreach (var (name, target, type) in entries)
{
    var method = fixture.GetMethod(name)!;
    var bytes = method.GetMethodBody()!.GetILAsByteArray()!;
    int token = BinaryPrimitives.ReadInt32LittleEndian(bytes.AsSpan(6));
    var declaration = (MethodInfo)method.Module.ResolveMethod(token)!;
    if (bytes[5] != 0x6f || token != MetadataTokens.GetToken(target) || declaration.DeclaringType != type ||
        declaration.Name != "ToString" || !declaration.IsPublic || !declaration.IsVirtual ||
        declaration.IsStatic || declaration.ReturnType != typeof(string) || declaration.GetParameters().Length != 0)
        throw new InvalidDataException($"Unexpected declaration for {name}");
    var results = inputs.Select(method.CreateDelegate<Func<int, int>>()).ToArray();
    if (!results.SequenceEqual(inputs.Select(x => x ^ 1)))
        throw new InvalidDataException($"Description mismatch for {name}");
    cases.Add($"{owner}\t{name}\t{string.Join("\t", results)}");
    sites.Add($"{owner}::{name}\tIL_0005\t6F\t{token:X8}\t{owner}::{name}\t{method.MetadataToken:X8}");
}
File.WriteAllText("cases.tsv", string.Join("\n", cases.Take(2)) + "\n");
File.WriteAllText("slots.tsv", string.Join("\n", cases.Skip(2)) + "\n");
File.WriteAllText("sites.tsv", string.Join("\n", sites) + "\n");
Console.WriteLine($"{Environment.Version} {entries.Count}");
