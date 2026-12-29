using System.Buffers.Binary;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.PortableExecutable;
using System.Runtime.Loader;

public sealed class Marker { }

public static class Entry
{
#if REVERSE
    public static long[] Wide() => Array.Empty<long>();
    public static int[] Narrow() => Array.Empty<int>();
#else
    public static int[] Narrow() => Array.Empty<int>();
    public static long[] Wide() => Array.Empty<long>();
#endif
    public static Marker[] Local() => Array.Empty<Marker>();
    public static DateTime[] Foreign() => Array.Empty<DateTime>();
    public static T[] Open<T>() => Array.Empty<T>();

    static IEnumerable<string> Leaves(string path)
    {
        using var stream = File.OpenRead(path);
        using var pe = new PEReader(stream);
        var reader = pe.GetMetadataReader();
        foreach (var key in reader.AssemblyReferences)
        {
            var reference = reader.GetAssemblyReference(key);
            var assembly = reference.GetAssemblyName();
            if (assembly.Name is not ("System.Runtime" or "System.Private.CoreLib"))
                yield return assembly.FullName + ", Flags=" + (int)reference.Flags;
        }
    }

    // The two collectible contexts get identical caller bytes but share
    // framework definitions. Retain the old marker through Unload to compare
    // it with a new load; this is an identity test, not a GC assertion.
    static void CheckContexts(Module source)
    {
        var bytes = File.ReadAllBytes(source.FullyQualifiedName);
        Type? previous = null;
        var survivor = new AssemblyLoadContext("survivor", isCollectible: true);
        try
        {
            var original = survivor.LoadFromStream(new MemoryStream(bytes));
            for (int generation = 0; generation < 2; ++generation)
            {
                var active = new AssemblyLoadContext("active", isCollectible: true);
                try
                {
                    var current = active.LoadFromStream(new MemoryStream(bytes));
                    var marker = current.GetType(nameof(Marker), throwOnError: true)!;
                    if (current.ManifestModule.ModuleVersionId != source.ModuleVersionId ||
                        marker == previous || marker == original.GetType(nameof(Marker), throwOnError: true))
                        throw new InvalidDataException("caller type alias");
                    previous = marker;
                    foreach (var name in new[] { nameof(Local), nameof(Foreign) })
                    {
                        var body = typeof(Entry).GetMethod(name)!.GetMethodBody()!.GetILAsByteArray()!;
                        int token = BinaryPrimitives.ReadInt32LittleEndian(body.AsSpan(1));
                        var first = (MethodInfo)original.ManifestModule.ResolveMethod(token)!;
                        var next = (MethodInfo)current.ManifestModule.ResolveMethod(token)!;
                        var expected = name == nameof(Local) ? marker : typeof(DateTime);
                        if (next.GetGenericMethodDefinition() != first.GetGenericMethodDefinition() ||
                            next.DeclaringType != typeof(Array) || next.GetGenericArguments().Single() != expected ||
                            (first == next) != (name == nameof(Foreign)))
                            throw new InvalidDataException("wrong closed method identity");
                    }
                }
                finally { active.Unload(); }
            }
        }
        finally { survivor.Unload(); }
    }

    public static void Main(string[] args)
    {
        var source = typeof(Entry).Module;
        var core = typeof(Array).Module;
        CheckContexts(source);
        var inputs = new[] { source.FullyQualifiedName, args[0], core.FullyQualifiedName };
        File.WriteAllLines(args[1], inputs.SelectMany(Leaves).Distinct());
        foreach (var name in new[] { nameof(Narrow), nameof(Wide), nameof(Local), nameof(Foreign) })
        {
            var caller = typeof(Entry).GetMethod(name)!;
            var body = caller.GetMethodBody()!.GetILAsByteArray()!;
            if (body[0] != 0x28) throw new InvalidDataException("expected call at IL_0000");
            int token = BinaryPrimitives.ReadInt32LittleEndian(body.AsSpan(1));
            var method = (MethodInfo)source.ResolveMethod(token)!;
            var argument = method.GetGenericArguments().Single();
            var values = (Array)caller.Invoke(null, null)!;
            if (method.Module != core || method.DeclaringType != typeof(Array) || method.Name != "Empty" ||
                method.ContainsGenericParameters || method.ReturnType != argument.MakeArrayType() ||
                values.GetType() != method.ReturnType || values.Length != 0)
                throw new InvalidDataException("unexpected reference target");
            Console.WriteLine(string.Join("\t", name, token, method.DeclaringType.MetadataToken,
                method.MetadataToken, Convert.ToHexString(core.ModuleVersionId.ToByteArray()),
                Convert.ToHexString(core.ResolveSignature(method.MetadataToken)), argument.FullName));
        }
    }
}
