using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.Loader;

static class Program
{
    // Verify the registered files against the framework selected by dotnet.
    // Default may already hold CoreLib; do not attempt to load a second copy.
    private static void Inventory(string path)
    {
        using var pe = new PEReader(File.OpenRead(path));
        var reader = pe.GetMetadataReader();
        var name = AssemblyName.GetAssemblyName(path);
        var module = reader.GetGuid(reader.GetModuleDefinition().Mvid);
        var direct = Assembly.Load(name.Name!);
        var fromContext = AssemblyLoadContext.Default.LoadFromAssemblyName(name);
        if (direct != fromContext || direct.ManifestModule.ModuleVersionId != module ||
            direct.FullName != name.FullName || direct.GetName().FullName != name.FullName)
            throw new InvalidDataException("Default resolution disagrees with " + path);
        var references = direct.GetReferencedAssemblies();
        if (references.Length != reader.AssemblyReferences.Count)
            throw new InvalidDataException("AssemblyRef count");
        Console.WriteLine($"image\t{name.Name}\t{name.FullName}\t{module:D}\t{references.Length}");
        foreach (var handle in reader.AssemblyReferences)
        {
            var row = reader.GetAssemblyReference(handle);
            var reference = row.GetAssemblyName().FullName;
            if (references[MetadataTokens.GetRowNumber(handle) - 1].FullName != reference)
                throw new InvalidDataException("AssemblyRef order or identity");
            Console.WriteLine($"ref\t{name.Name}\t{MetadataTokens.GetToken(handle):X8}\t{reference}");
        }
    }

    private static void Examine(string path)
    {
        var entry = AssemblyLoadContext.Default.LoadFromAssemblyPath(path).GetType("Registered.Entry", true)!;
        var methods = entry.GetMethods(BindingFlags.DeclaredOnly | BindingFlags.Public | BindingFlags.Static);
        foreach (var method in methods.OrderBy(method => method.MetadataToken))
        {
            foreach (int value in new[] { 17, -9 })
            {
                try
                {
                    int output = (int)method.Invoke(null, new object[] { value })!;
                    Console.WriteLine($"{method.Name}\t{method.MetadataToken:X8}\t{value}\t{output}\t");
                }
                catch (TargetInvocationException error) when (error.InnerException is FileNotFoundException or FileLoadException)
                {
                    Console.WriteLine($"{method.Name}\t{method.MetadataToken:X8}\t{value}\t\t{error.InnerException.GetType().FullName}");
                }
            }
        }
    }

    public static void Main(string[] args)
    {
        if (args.Length == 2)
        {
            Inventory(args[0]);
            Inventory(args[1]);
        }
        else if (args.Length == 1)
        {
            Examine(args[0]);
        }
        else
        {
            throw new ArgumentException("Need two implementation images or one caller DLL");
        }
    }
}
