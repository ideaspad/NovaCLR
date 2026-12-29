using System;
using System.Globalization;
using System.IO;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Linq;
using System.Reflection;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
var values = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
foreach (var method in typeof(OptionalRoots).GetMethods(BindingFlags.Public | BindingFlags.Static))
{
    var call = method.CreateDelegate<Func<int, int>>();
    Console.WriteLine($"OptionalRoots\t{method.Name}\t" + string.Join("\t", values.Select(call)));
}

// Resolve this build's actual MemberRefs independently of the native trace.
var module = typeof(OptionalRoots).Module;
using (var image = new PEReader(File.OpenRead(module.FullyQualifiedName)))
using (var members = new StreamWriter("gc-members.tsv"))
{
    var local = typeof(OptionalRoots).GetMethod("Collect", BindingFlags.Static | BindingFlags.NonPublic);
    members.WriteLine($"Helper\t0\t{local.MetadataToken:X8}");
    var reader = image.GetMetadataReader();
    foreach (var handle in reader.MemberReferences)
    {
        var member = reader.GetMemberReference(handle);
        if (member.Parent.Kind != HandleKind.TypeReference) continue;
        var owner = reader.GetTypeReference((TypeReferenceHandle)member.Parent);
        if (!reader.StringComparer.Equals(owner.Namespace, "System") ||
            !reader.StringComparer.Equals(owner.Name, "GC")) continue;
        var token = MetadataTokens.GetToken(handle);
        var method = module.ResolveMethod(token);
        if (method.DeclaringType != typeof(GC)) throw new InvalidDataException();
        if (method.Name == nameof(GC.Collect) || method.Name == nameof(GC.WaitForPendingFinalizers))
            members.WriteLine($"{method.Name}\t{method.GetParameters().Length}\t{token:X8}");
    }
}
