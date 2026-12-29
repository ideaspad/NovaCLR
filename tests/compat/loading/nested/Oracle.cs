using System.Reflection;
using System.Runtime.Loader;

if (args.Length != 2 || Environment.Version.Major != 10)
{
    throw new ArgumentException("Expected fixture and incomplete image paths under .NET 10");
}

string path = args[0];
foreach (bool complete in new[] { false, true })
{
    var context = new AssemblyLoadContext("nested-forwarding", isCollectible: true);
    Assembly Load(string file)
    {
        using var stream = File.OpenRead(file);
        return context.LoadFromStream(stream);
    }

    var target = Load(complete ? Path.Combine(path, "Impl.dll") : args[1]);
    var relay = Load(Path.Combine(path, "Relay.dll"));
    var facade = Load(Path.Combine(path, "Facade.dll"));
    if (!complete && target.GetType("Example.Unrelated+Inner", true)!.Assembly != target)
    {
        throw new InvalidDataException("Missing unrelated nested type");
    }
    foreach (var source in new[] { target, relay, facade })
    {
        var outer = source.GetType("Example.Outer", true)!;
        var inner = source.GetType("Example.Outer+Inner", false);
        if (outer.Assembly != target || (inner != null) != complete ||
            (inner != null && (inner.DeclaringType != outer || inner.Assembly != target)))
        {
            throw new InvalidDataException("Unexpected type identity");
        }
        Console.WriteLine($".NET {Environment.Version} {source.GetName().Name} -> {outer} {inner?.ToString() ?? "missing"}");
    }
    context.Unload();
}
