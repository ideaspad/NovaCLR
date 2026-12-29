using System.Buffers.Binary;
using System.Reflection;
using System.Runtime.Loader;

if (args.Length != 5 || Environment.Version.Major != 10)
    throw new ArgumentException("Expected .NET 10 and assemblies, alternative, resources, caller, output.");

string assemblies = args[0], alternative = args[1], resources = args[2], caller = args[3];
const string outer = "Example.Outer", inner = "Example.Outer+Inner";
const string loopA = "Cycle.LoopA", loopB = "Cycle.LoopB";
var trace = new List<string>();

static Assembly Load(AssemblyLoadContext context, string directory, string stem)
{
    using var input = File.OpenRead(Path.Combine(directory, stem + ".dll"));
    return context.LoadFromStream(input);
}

AssemblyLoadContext Borrow(Func<Assembly> offer)
{
    var context = new AssemblyLoadContext("borrower", isCollectible: true);
    context.Resolving += (_, request) => { trace.Add($"first {request.FullName}"); return null; };
    context.Resolving += (_, request) => { trace.Add($"share {request.FullName}"); return offer(); };
    context.Resolving += (_, _) => throw new InvalidOperationException("Resolution should have stopped.");
    return context;
}

void Record(Type type)
{
    string id = Convert.ToHexStringLower(type.Module.ModuleVersionId.ToByteArray());
    trace.Add($"{type.FullName} {type.Assembly.FullName} {id} {type.MetadataToken & 0x00ffffff}");
}

static int Invoke(Type type, string method, int value) =>
    type.GetMethod(method)!.CreateDelegate<Func<int, int>>()(value);

// Observe the actual MemberRef in the already executed method. Calling
// LoadFromAssemblyName on the consumer would perform a new resolution.
static Type CalledType(Type caller)
{
    var method = caller.GetMethod("Run")!;
    var il = method.GetMethodBody()!.GetILAsByteArray()!;
    if (il.Length < 7 || il[0] != 0x02 || il[1] != 0x28)
        throw new InvalidDataException("Expected ldarg.0 and call.");
    int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(2));
    return method.Module.ResolveMethod(token)!.DeclaringType!;
}

void Read(Assembly assembly)
{
    using var stream = assembly.GetManifestResourceStream("Text")!;
    using var output = new MemoryStream();
    stream.CopyTo(output);
    trace.Add($"resource {assembly.GetName().Name} {Convert.ToHexStringLower(output.ToArray())}");
}

// The same type imported via Relay is identical to its provider's definition.
// Loading the same bytes into a third context must produce a distinct type.
var owner = new AssemblyLoadContext("owner", isCollectible: true);
var other = new AssemblyLoadContext("other", isCollectible: true);
var copy = new AssemblyLoadContext("copy", isCollectible: true);
var impl = Load(owner, alternative, "Impl");
var original = Load(other, assemblies, "Impl");
var duplicate = Load(copy, alternative, "Impl");
var relay = Load(owner, assemblies, "Relay");
var secondRelay = Load(other, assemblies, "Relay");
var imported = Borrow(() => relay);
var separate = Borrow(() => secondRelay);
var facade = Load(imported, assemblies, "Facade");
var secondFacade = Load(separate, assemblies, "Facade");
foreach (string name in new[] { outer, inner })
{
    var first = facade.GetType(name, true)!;
    var second = secondFacade.GetType(name, true)!;
    Record(first);
    Record(second);
    trace.Add($"same {first == impl.GetType(name, true)} {second == original.GetType(name, true)} " +
              $"{first == second} {first == duplicate.GetType(name, true)}");
}
trace.Add($"apply {Invoke(facade.GetType(outer, true)!, "Apply", 7)}");
owner.Unload();
trace.Add($"retained {Invoke(facade.GetType(outer, true)!, "Apply", -11)}");
imported.Unload();
separate.Unload();
other.Unload();
copy.Unload();

// A resolving handler returns an existing assembly, even for a different version.
foreach (var (scenario, peer, forwarder) in new[]
{
    ("higher", "forward/LoopB", "forward/LoopFacade"),
    ("lower", "low-major/LoopB", "high/LoopFacade")
})
{
    trace.Add(scenario);
    var provider = new AssemblyLoadContext(scenario, isCollectible: true);
    var shared = Load(provider, resources, peer);
    Load(provider, resources, "LoopA");
    var consumer = Borrow(() => shared);
    var forwarding = Load(consumer, resources, forwarder);
    var type = forwarding.GetType(loopB, true)!;
    Record(type);
    trace.Add($"forward {type == shared.GetType(loopB, true)} {Invoke(type, "Run", 13)}");
    consumer.Unload();
    provider.Unload();
}

// Keep two LoopA definitions live. Only the provider's Bump belongs to LoopB.
var cycle = new AssemblyLoadContext("cycle", isCollectible: true);
var peerB = Load(cycle, resources, "LoopB");
var peerA = Load(cycle, resources, "LoopA");
var wrong = Borrow(() => peerA);
var wrongCaller = Load(wrong, caller, "LoopA").GetType(loopA, true)!;
try
{
    Invoke(wrongCaller, "Run", 3);
    throw new InvalidOperationException("Unexpectedly accepted a mismatched assembly.");
}
catch (FileLoadException)
{
    trace.Add("FileLoadException");
}
wrong.Unload();

var client = Borrow(() => peerB);
var root = Load(client, caller, "LoopA");
var local = root.GetType(loopA, true)!;
var source = peerA.GetType(loopA, true)!;
trace.Add($"run {Invoke(local, "Run", 3)}");
var bound = CalledType(local);
var back = CalledType(bound);
Record(local);
Record(bound);
Record(back);
trace.Add($"closed {local == source} {back == source} {bound.Assembly == peerB}");
trace.Add($"bump {Invoke(local, "Bump", 3)} {Invoke(source, "Bump", 3)}");
cycle.Unloading += _ => trace.Add("provider unloading");
client.Unloading += _ => trace.Add("consumer unloading");
cycle.Unload();
trace.Add($"retained {Invoke(local, "Run", -4)} {Invoke(local, "Run", int.MaxValue)}");
Read(bound.Assembly);
Read(back.Assembly);
client.Unload();

File.WriteAllLines(args[4], trace);
Console.WriteLine($"Microsoft .NET {Environment.Version}: {trace.Count} shared dependency observations");
