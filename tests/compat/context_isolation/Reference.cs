using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Runtime.Loader;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.Major != 10 || args.Length != 5)
{
    throw new InvalidOperationException("Expected .NET 10, Root, Middle, Leaf A/B and a lower version");
}

static Assembly Load(AssemblyLoadContext context, string path)
{
    using var stream = File.OpenRead(path);
    var image = context.LoadFromStream(stream);
    if (AssemblyLoadContext.GetLoadContext(image) != context)
    {
        throw new InvalidDataException("Assembly escaped its context");
    }
    return image;
}

static MethodInfo Evaluate(Assembly image)
{
    var type = image.GetType($"Linked.{image.GetName().Name}", throwOnError: true)!;
    return type.GetMethod("Evaluate", [typeof(int)]) ?? throw new MissingMethodException();
}

static void CheckCall(MethodInfo caller, MethodInfo callee)
{
    var body = caller.GetMethodBody()!.GetILAsByteArray()!;
    if (body is not [0x02, 0x28, _, _, _, 0x0a, ..] ||
        caller.Module.ResolveMethod(BinaryPrimitives.ReadInt32LittleEndian(body.AsSpan(2))) != callee)
    {
        throw new InvalidDataException($"Wrong target for {caller.DeclaringType}");
    }
}

static void WriteResults(int index, string name, MethodInfo method)
{
    int[] inputs = [-42, 0, -1, 1, 7001];
    var call = method.CreateDelegate<Func<int, int>>();
    Console.WriteLine($"{index}\t{name}\t{string.Join('\t', inputs.Select(x => call(x)))}");
}

// Other live contexts already have a matching Leaf. A missing or too-old
// definition must still trigger this context's own resolution attempt.
static void CheckUnresolved(string[] paths, Assembly exact, bool preloadLower)
{
    var context = new AssemblyLoadContext(preloadLower ? "lower" : "missing", isCollectible: true);
    try
    {
        if (preloadLower)
        {
            Load(context, paths[4]);
        }
        var requests = new List<string>();
        context.Resolving += (_, name) =>
        {
            requests.Add(name.FullName);
            return null;
        };
        Load(context, paths[1]);
        var call = Evaluate(Load(context, paths[0])).CreateDelegate<Func<int, int>>();
        try
        {
            call(0);
            throw new InvalidDataException("Unexpected cross-context dependency");
        }
        catch (FileNotFoundException e) when (e.FileName == exact.FullName)
        {
            // JIT compilation and invocation can both retry a failed bind.
            // Every attempt must still ask for the original AssemblyRef.
            if (requests.Count == 0 || requests.Any(name => name != exact.FullName))
            {
                throw new InvalidDataException($"Unexpected resolution sequence {string.Join(',', requests)}");
            }
            Console.Error.WriteLine($"{context.Name} {e.GetType().Name} attempts={requests.Count} requested={requests[0]}");
        }
    }
    finally
    {
        context.Unload();
    }
}

var a = new AssemblyLoadContext("A", isCollectible: true);
var b = new AssemblyLoadContext("B", isCollectible: true);
try
{
    AssemblyLoadContext[] contexts = [a, b];
    Assembly[] leaves = [Load(a, args[2]), Load(b, args[3])];
    var lower = AssemblyName.GetAssemblyName(args[4]);
    if (leaves[0].FullName != leaves[1].FullName ||
        leaves[0].ManifestModule.ModuleVersionId == leaves[1].ManifestModule.ModuleVersionId ||
        lower.Name != leaves[0].GetName().Name || lower.Version! >= leaves[0].GetName().Version! ||
        Evaluate(leaves[0]).DeclaringType == Evaluate(leaves[1]).DeclaringType)
    {
        throw new InvalidDataException("Expected distinct definitions and a lower version");
    }
    Console.Error.WriteLine($".NET {Environment.Version} {leaves[0].FullName} lower={lower.Version}");
    for (int i = 0; i < contexts.Length; i++)
    {
        var leaf = Evaluate(leaves[i]);
        var middle = Evaluate(Load(contexts[i], args[1]));
        var root = Evaluate(Load(contexts[i], args[0]));
        CheckCall(root, middle);
        CheckCall(middle, leaf);
        if (root.MetadataToken != 0x06000001 || middle.MetadataToken != root.MetadataToken ||
            leaf.MetadataToken != root.MetadataToken)
        {
            throw new InvalidDataException("Token collision fixture changed");
        }
        var body = leaf.GetMethodBody()!.GetILAsByteArray()!;
        int offset = body switch
        {
            [0x02, 0x19, 0xd8, 0x2a] when i == 0 => 2,
            [0x02, 0x1f, 0xfb, 0xd8, 0x1f, 0x11, 0xd6, 0x2a] when i == 1 => 3,
            _ => throw new InvalidDataException(Convert.ToHexString(body))
        };
        Console.Error.WriteLine($"{i} mvid={leaf.Module.ModuleVersionId} token={leaf.MetadataToken:X8}");
        WriteResults(i, "root", root);
        WriteResults(i, "leaf", leaf);
        try
        {
            root.CreateDelegate<Func<int, int>>()(int.MaxValue);
            throw new InvalidDataException("Expected checked multiply to throw");
        }
        catch (OverflowException)
        {
            Console.WriteLine($"{i}\torigin\t0x{leaf.MetadataToken:X8} IL_{offset:X4} " +
                              $"[{leaf.Module.ScopeName}!{leaf.DeclaringType}.{leaf.Name}]");
        }
    }
    CheckUnresolved(args, leaves[0], preloadLower: false);
    CheckUnresolved(args, leaves[0], preloadLower: true);
}
finally
{
    a.Unload();
    b.Unload();
}
