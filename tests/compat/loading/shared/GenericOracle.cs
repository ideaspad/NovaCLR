using System.Globalization;
using System.Reflection;
using System.Runtime.Loader;

if (args.Length != 1 || Environment.Version.Major != 10)
    throw new ArgumentException("Expected .NET 10 and the input tree.");

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
var lines = new List<string>();

Assembly Load(AssemblyLoadContext context, string project, string assembly)
{
    string path = Path.Combine(args[0], project, "bin", "Release", "net10.0", assembly + ".dll");
    using var stream = File.OpenRead(path);
    return context.LoadFromStream(stream);
}

static string Identity(Type type)
{
    string id = Convert.ToHexStringLower(type.Module.ModuleVersionId.ToByteArray());
    return $"{type.Assembly.FullName} {id} {type.MetadataToken & 0xffffff}";
}

static string Failure(string reason, Type type, string name, int offset, byte opcode)
{
    var method = type.GetMethod(name)!;
    var il = method.GetMethodBody()!.GetILAsByteArray()!;
    if (offset >= il.Length || il[offset] != opcode)
        throw new InvalidDataException($"Changed call or arithmetic site: {type}.{name}");
    return $"{reason} {method.MetadataToken} {offset}";
}

foreach (string scenario in new[] { "Higher", "Facade", "Wrong" })
{
    var provider = new AssemblyLoadContext("provider", isCollectible: true);
    var leaf = Load(provider, scenario == "Wrong" ? "Wrong" : "Leaf", "Leaf");
    var target = scenario == "Higher"
        ? Load(provider, "Higher", "Middle")
        : Load(provider, "Impl", "MiddleImpl");
    var offered = scenario == "Higher" ? target : Load(provider, "Facade", "Middle");
    var consumer = new AssemblyLoadContext("consumer", isCollectible: true);
    int requests = 0;
    consumer.Resolving += (_, name) =>
    {
        if (name.Name != "Middle" || name.Version != new Version(1, 0, 0, 0) || ++requests != 1)
            throw new InvalidOperationException($"Unexpected request {name.FullName}");
        return offered;
    };
    var local = Load(consumer, "Leaf", "Leaf");
    var root = Load(consumer, "Root", "Root");
    var entry = root.GetType("GenericCaller", true)!;
    var targetType = target.GetType("Linked.MiddleGeneric", true)!;
    var remoteType = leaf.GetType("Linked.LeafGeneric", true)!;
    var localType = local.GetType("Linked.LeafGeneric", true)!;
    if (offered.GetType("Linked.MiddleGeneric", true) != targetType || localType == remoteType ||
        local.FullName != leaf.FullName)
        throw new InvalidOperationException("Unexpected shared type identity.");

    lines.Add($"{scenario} {Identity(targetType)}");
    lines.Add($"remote {Identity(remoteType)}");
    lines.Add($"local {Identity(localType)}");
    // Keep the same caller and its closed method references across Unload().
    foreach (bool retained in new[] { false, true })
    {
        if (retained)
            provider.Unload();
        foreach (int x in new[] { 17, -3, 0, int.MinValue, int.MaxValue })
        {
            foreach (string name in new[] { "Echo", "Constrained", "Sum", "Rotate", "Last", "Local" })
            {
                var execute = entry.GetMethod(name)!.CreateDelegate<Func<int, int>>();
                string result;
                try { result = execute(x).ToString(CultureInfo.InvariantCulture); }
                // Missing/constraint failures occur at the attempted call,
                // while overflow comes from add.ovf in the leaf definition.
                catch (MissingMethodException) { result = Failure("missing", targetType, name, 1, 0x28); }
                catch (System.Security.VerificationException) { result = Failure("constraint", targetType, name, 1, 0x28); }
                catch (OverflowException) { result = Failure("overflow", remoteType, name, 2, 0xd6); }
                lines.Add($"{name} {x} {result}");
            }
        }
        if (requests != 1)
            throw new InvalidOperationException("Expected one external resolution.");
    }
    consumer.Unload();
}

File.WriteAllLines(Path.Combine(args[0], "generic.txt"), lines);
Console.WriteLine($"Microsoft .NET {Environment.Version}: {lines.Count} generic binding and call results");
