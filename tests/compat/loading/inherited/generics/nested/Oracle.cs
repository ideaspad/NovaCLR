using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Runtime.Loader;

if (args.Length != 1 || Environment.Version.Major != 10)
    throw new ArgumentException("Expected .NET 10 and a project tree.");
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
var context = new AssemblyLoadContext("nested", isCollectible: true);
string PathFor(string project, string name) =>
    Path.Combine(args[0], project, "bin", "Release", "net10.0", name + ".dll");
Assembly Load(string project, string name)
{
    using var stream = File.OpenRead(PathFor(project, name));
    return context.LoadFromStream(stream);
}

// Do not use the compile-time ChainTarget next to ChainCaller.
Load("Neighbor", "Neighbor");
var correct = Load("Base", "ChainBase").GetName();
var middle = Load("Middle", "ChainMiddle");
var reference = middle.GetReferencedAssemblies().Single(r => r.Name == correct.Name);
var older = AssemblyName.GetAssemblyName(PathFor("nested/Version", "ChainBase"));
if (reference.FullName != correct.FullName || older.Version == null || older.Version >= reference.Version)
    throw new InvalidDataException("Expected a lower assembly version.");
older.Version = reference.Version;
if (older.FullName != reference.FullName)
    throw new InvalidDataException("Expected the same assembly identity except for version.");
Load("Target", "ChainTarget");
var bridge = Load("Caller", "ChainCaller");
var entry = Load("nested/Entry", "Entry").GetType("NestedEntry", true)!;
var methods = entry.GetMethods(BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly);
if (methods.Length != 9) throw new InvalidDataException("Unexpected nested entry count.");
int sites = 0;
var members = new HashSet<int>();
using var output = new StreamWriter(Path.Combine(args[0], "nested", "expected.txt"));
using var locations = new StreamWriter(Path.Combine(args[0], "nested", "sites.txt"));
foreach (var method in methods)
{
    // Verify the actual outer IL. A local replacement or direct call to a
    // base class would bypass the nested binding this case is meant to test.
    var il = method.GetMethodBody()!.GetILAsByteArray()!;
    var calls = new List<MethodBase>();
    for (int i = 0; i < il.Length;)
    {
        byte op = il[i++];
        if (op is 0x02 or 0x58 or 0x2a) continue; // ldarg.0, add, ret
        if (op != 0x28) throw new InvalidDataException("Unexpected wrapper opcode.");
        int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(i));
        i += sizeof(int);
        var target = method.Module.ResolveMethod(token)!;
        if (token >> 24 != 10 || target.Module != bridge.ManifestModule ||
            target.DeclaringType?.FullName != "GenericEntry")
            throw new InvalidDataException("Expected a MemberRef into ChainCaller.");
        ++sites;
        members.Add(token);
        calls.Add(target);
    }
    string[] expected = method.Name == "Combined" ? ["ErasedMethod", "ReorderedPair", "FixedEcho"] : [method.Name];
    if (!calls.Select(call => call.Name).SequenceEqual(expected))
        throw new InvalidDataException("Unexpected nested call order.");

    // A failed binding belongs to the first inherited call in ChainCaller.
    // Composite first calls a local generic helper. Its body owns the site.
    var source = calls[0];
    var body = source.GetMethodBody()!.GetILAsByteArray()!;
    if (method.Name == "Composite")
    {
        if (body[2] != 0x28) throw new InvalidDataException("Expected a local call from Composite.");
        source = bridge.ManifestModule.ResolveMethod(BinaryPrimitives.ReadInt32LittleEndian(body.AsSpan(3)))!;
        if (source.DeclaringType != calls[0].DeclaringType || source.Name != "Inner" ||
            source.GetGenericArguments().Single() != typeof(int))
            throw new InvalidDataException("Expected Inner<int>.");
        body = source.GetMethodBody()!.GetILAsByteArray()!;
    }
    int offset = body.Length - 6;
    if (offset < 0 || body[offset] != 0x28 || body[^1] != 0x2a)
        throw new InvalidDataException("Expected an inherited call before ret.");
    var invoke = method.CreateDelegate<Func<int, int>>();
    output.Write(method.Name);
    foreach (int input in new[] { 17, -3, 0, int.MinValue, int.MaxValue })
    {
        int value = invoke(input);
        output.Write($" {input} {value}");
        if (input == 17)
            locations.WriteLine($"{method.Name} {source.Name} {source.MetadataToken} {offset} {value}");
    }
    output.WriteLine();
}
if (sites != 11) throw new InvalidDataException("Unexpected external call count.");
context.Unload();
Console.WriteLine($".NET {Environment.Version} verified {sites} external call sites, " +
                  $"{members.Count} distinct MemberRefs and 45 results.");
