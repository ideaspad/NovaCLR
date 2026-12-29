using System;
using System.IO;
using System.Reflection;
using System.Runtime.Loader;

// Microsoft .NET reference only. The scalar consumer never receives this program.
public static class ResolverReference
{
    private static string Query(AssemblyLoadContext context, string name, Assembly expected)
    {
        try
        {
            var actual = context.LoadFromAssemblyName(new AssemblyName(name));
            return actual == expected ? "hit" : "different";
        }
        catch (FileNotFoundException) { return "missing"; }
    }

    private static void Order(string arg, byte[] image, AssemblyName identity)
    {
        var split = arg.Split('-');
        string destination = split[0];
        string before = split[1];
        string text = split[2];
        var normal = AssemblyLoadContext.Default;
        var old = new AssemblyLoadContext("old", true);
        var own = before == "own" ? new AssemblyLoadContext("own", true) : null;
        var ctx = before == "default" ? normal : before == "peer" ? old : own;
        string name = identity.Name;
        string first = text switch
        {
            "full" => identity.FullName,
            "lower" => name.ToLowerInvariant(),
            "upper" => name.ToUpperInvariant(),
            "lowerFull" => identity.FullName.Replace(name, name.ToLowerInvariant()),
            "higher" => identity.FullName.Replace("Version=" + identity.Version, "Version=3.0.0.0"),
            _ => name
        };
        string miss = before == "clean" ? "-" : Query(ctx, first, null);
        own ??= new AssemblyLoadContext("own", true);
        var owner = destination == "default" ? normal : own;
        var loaded = owner.LoadFromStream(new MemoryStream(image));
        var fresh = new AssemblyLoadContext("fresh", true);
        string[] names =
        {
            name, name.ToLowerInvariant(), name.ToUpperInvariant(), identity.FullName,
            identity.FullName.Replace("Version=" + identity.Version, "Version=2.9.999.999"),
            identity.FullName.Replace("Version=" + identity.Version, "Version=3.0.0.0"), name
        };
        foreach (var target in new[] { own, old, fresh, normal })
        {
            string observed = "";
            foreach (string key in names) observed += Query(target, key, loaded)[0];
            Console.WriteLine($"{arg}\t{miss}\t{target.Name}\t{observed}");
        }
        own.Unload();
        old.Unload();
        fresh.Unload();
    }

    private static void Supply(string mode, byte[] image, AssemblyName identity)
    {
        var owner = new AssemblyLoadContext("supply", true);
        string name = identity.Name;
        string request = mode switch
        {
            "supply-lower" => name.ToLowerInvariant(),
            "supply-upper" => name.ToUpperInvariant(),
            "supply-lowerFull" => identity.FullName.Replace(name, name.ToLowerInvariant()),
            _ => name
        };
        Assembly supplied = null;
        int count = 0;
        Assembly Resolve(AssemblyLoadContext requester, AssemblyName key)
        {
            ++count;
            supplied = requester.LoadFromStream(new MemoryStream(image));
            return supplied;
        }
        owner.Resolving += Resolve;
        var result = owner.LoadFromAssemblyName(new AssemblyName(request));
        owner.Resolving -= Resolve;
        if (count != 1 || result != supplied || AssemblyLoadContext.GetLoadContext(result) != owner)
            throw new InvalidOperationException("Unexpected result from the resolver");
        string observed = "";
        foreach (string key in new[] { name, request, name.ToLowerInvariant(), name.ToUpperInvariant(), identity.FullName, name })
            observed += Query(owner, key, supplied)[0];
        Console.WriteLine($"{mode}\t{count}\t{observed}");
        owner.Unload();
    }

    private static void Cache(string source, string role, byte[] image)
    {
        var owner = new AssemblyLoadContext("owner", true);
        var provider = role switch
        {
            "same" => owner,
            "default" => AssemblyLoadContext.Default,
            _ => new AssemblyLoadContext("provider", role == "collectible")
        };
        var target = role == "default" && source == "signed" ? typeof(Console).Assembly
            : source == "entry" ? Assembly.GetExecutingAssembly()
            : provider.LoadFromStream(new MemoryStream(image));
        if (AssemblyLoadContext.GetLoadContext(target) != provider)
            throw new InvalidOperationException("Unexpected provider");
        // A higher request forces the callback even when the provider is Default.
        var request = target.GetName();
        request.Version = new Version(64000, 0, 0, 0);
        string name = request.FullName;
        int calls = 0;
        Assembly Supply(AssemblyLoadContext context, AssemblyName requested)
        {
            if (context != owner || requested.FullName != name)
                throw new InvalidOperationException("Unexpected request");
            ++calls;
            return target;
        }

        string Read() => Query(owner, name, target) + calls;
        owner.Resolving += Supply;
        string first = Read();
        string again = Read();
        owner.Unload();
        string unloading = Read();
        owner.Resolving -= Supply;
        string removed = Read();
        Console.WriteLine($"{source}\t{role}\t{target.FullName}\t{first}\t{again}\t{unloading}\t{removed}");
        if (owner != provider && provider.IsCollectible) provider.Unload();
    }

    public static void Main(string[] args)
    {
        if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException("Runtime patch");
        var image = File.ReadAllBytes(args[1]);
        if (args[0] != "cache")
        {
            var identity = AssemblyName.GetAssemblyName(args[1]);
            if (args[0].StartsWith("supply-")) Supply(args[0], image, identity);
            else Order(args[0], image, identity);
            return;
        }

        var signed = File.ReadAllBytes(typeof(Console).Assembly.Location);
        foreach (string role in new[] { "same", "collectible", "fixed", "default" })
        {
            Cache("unsigned", role, image);
            Cache("signed", role, signed);
        }
        Cache("entry", "default", null);
    }
}
