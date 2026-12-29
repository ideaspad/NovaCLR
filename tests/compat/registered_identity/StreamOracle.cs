using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.PortableExecutable;
using System.Runtime.Loader;

static class Program
{
    private const string Identity = "RegisteredPayload, Version=1.0.0.0, Culture=neutral, PublicKeyToken=null";

    private static Guid Inspect(string path)
    {
        using var pe = new PEReader(File.OpenRead(path));
        var metadata = pe.GetMetadataReader();
        var name = AssemblyName.GetAssemblyName(path);
        if (name.FullName != Identity || !metadata.GetAssemblyDefinition().PublicKey.IsNil)
            throw new InvalidDataException(path);
        return metadata.GetGuid(metadata.GetModuleDefinition().Mvid);
    }

    private static Assembly Preload(string path)
    {
        using var stream = File.OpenRead(path);
        return AssemblyLoadContext.Default.LoadFromStream(stream);
    }

    public static void Main(string[] args)
    {
        var a = Inspect(args[1]);
        var b = Inspect(args[2]);
        if (a == b || Environment.Version.ToString() != "10.0.14")
            throw new InvalidDataException("Wrong payloads or framework");
        var caller = AssemblyLoadContext.Default.LoadFromAssemblyPath(args[0]);
        if (caller.GetReferencedAssemblies().Any(n => n.Name == "RegisteredPayload"))
            throw new InvalidDataException("Caller must have no static reference to payload");
        var entry = caller.GetType("Registered.Entry", true)!;
        var first = args[3];
        var second = args[4];
        string registration = "empty";
        if (first != "-")
        {
            var original = Preload(first);
            if (original.ManifestModule.ModuleVersionId != Inspect(first))
                throw new InvalidDataException("Wrong first image");
            registration = "single";
            if (second != "-")
            {
                try
                {
                    if (Preload(second) != original)
                        throw new InvalidDataException("Duplicate instance in Default");
                    registration = "reused";
                }
                catch (FileLoadException) { registration = "rejected"; }
                if (registration != (first == second ? "reused" : "rejected"))
                    throw new InvalidDataException("Unexpected second preload");
            }
        }
        Console.WriteLine($"registry\t{registration}\t{a:D}\t{b:D}");
        foreach (string name in args.Skip(5))
        {
            var method = entry.GetMethod(name)!;
            foreach (int input in new[] { 17, -9 })
            {
                try
                {
                    int output = (int)method.Invoke(null, new object[] { input })!;
                    Console.WriteLine($"{name}\t{method.MetadataToken:X8}\t{input}\t{output}\t");
                }
                catch (TargetInvocationException ex) when (ex.InnerException is FileNotFoundException or FileLoadException)
                {
                    Console.WriteLine($"{name}\t{method.MetadataToken:X8}\t{input}\t\t{ex.InnerException.GetType().FullName}");
                }
            }
        }
    }
}
