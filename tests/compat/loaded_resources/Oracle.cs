using System.Reflection;
using System.Runtime.Loader;

static Assembly Load(string file)
{
    using var stream = File.OpenRead(file);
    return AssemblyLoadContext.Default.LoadFromStream(stream);
}

static string References(Assembly assembly)
{
    return string.Join(" | ", assembly.GetReferencedAssemblies().Select(name => name.FullName));
}

if (args is ["--manifest-controls", var sourcePath, var outputPath])
{
    ManifestControls.Write(sourcePath, outputPath);
    return;
}

Assembly entry = Load(args[0]);
AssemblyName? reference = entry.GetReferencedAssemblies().SingleOrDefault(x => x.Name == "Catalog");
if (reference != null && reference.Version != new Version(2, 0, 0, 0))
    throw new InvalidOperationException("unexpected Catalog version");
string target = reference?.FullName ?? "no-reference";
Console.Error.WriteLine($"{Environment.Version} width={IntPtr.Size} {entry.ManifestModule.ModuleVersionId} {target}");
Console.Error.WriteLine(References(entry));
if (args.Length == 2)
{
    Assembly peer = Load(args[1]);
    Console.Error.WriteLine($"{peer.ManifestModule.ModuleVersionId} {peer.FullName}");
    Console.Error.WriteLine(References(peer));
}
var type = entry.GetType("Loaded.App", throwOnError: true)!;
string[] methods = ["Direct", "Entry", "Simple", "Context", "Exact", "Identity", "EntryReferences", "References",
                    "EntryStream", "StreamNames", "PeerStream", "PeerManifest"];
foreach (string name in methods)
{
    if (name == "Direct" && reference == null)
        continue;
    var run = type.GetMethod(name)!.CreateDelegate<Func<int, int>>();
    Console.Write(name);
    foreach (int input in new[] { 0, 42, -9, int.MinValue, int.MaxValue })
    {
        try { Console.Write($" {run(input)}"); }
        catch (FileNotFoundException) { Console.Write(" FileNotFound"); }
        catch (FileLoadException) { Console.Write(" FileLoad"); }
    }
    Console.WriteLine();
}
