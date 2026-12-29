extern alias West;

using System;
using System.IO;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

// The reference VM supplies numeric results and definition tokens. In
// addition inspect the PE independently so a compiler-emitted TypeSpec can
// never turn the missing-row cases into ordinary delegate tests unnoticed.
public static class Oracle
{
    private static void Inspect()
    {
        using var input = File.OpenRead(typeof(Probe).Assembly.Location);
        using var pe = new PEReader(input);
        var reader = pe.GetMetadataReader();
        for (int i = 1; i <= reader.GetTableRowCount(TableIndex.MethodSpec); ++i)
        {
            var spec = reader.GetMethodSpecification(MetadataTokens.MethodSpecificationHandle(i));
            if (spec.Method.Kind != HandleKind.MemberReference) continue;
            var member = reader.GetMemberReference((MemberReferenceHandle)spec.Method);
            var name = reader.GetString(member.Name);
            if (member.Parent.Kind == HandleKind.TypeReference)
            {
                var owner = reader.GetTypeReference((TypeReferenceHandle)member.Parent);
                if (reader.GetString(owner.Namespace) == "Projects" && reader.GetString(owner.Name) == "Router")
                {
                    var origin = reader.GetAssemblyReference((AssemblyReferenceHandle)owner.ResolutionScope);
                    Console.WriteLine("@\t" + i + "\t" + reader.GetString(origin.Name) + "\t" + name +
                                      "\t" + Convert.ToHexString(reader.GetBlobBytes(spec.Signature)));
                }
            }
            if (name != "CreateDelegate") continue;
            var bytes = reader.GetBlobBytes(spec.Signature);
            var method = reader.GetBlobReader(spec.Signature);
            if (method.ReadByte() != 10 || method.ReadByte() != 1 ||
                method.ReadByte() != 21 || method.ReadByte() != 18) throw new InvalidDataException();
            var type = reader.GetTypeReference((TypeReferenceHandle)method.ReadTypeHandle());
            var scope = reader.GetAssemblyReference((AssemblyReferenceHandle)type.ResolutionScope);
            int matches = 0;
            for (int j = 1; j <= reader.GetTableRowCount(TableIndex.TypeSpec); ++j)
            {
                var row = reader.GetTypeSpecification(MetadataTokens.TypeSpecificationHandle(j));
                if (bytes.AsSpan(2).SequenceEqual(reader.GetBlobBytes(row.Signature)))
                    ++matches;
            }
            Console.WriteLine("!\t" + i + "\t" + reader.GetString(scope.Name) + "\t" + reader.GetString(type.Name) +
                              "\t" + Convert.ToHexString(method.ReadBytes(method.RemainingBytes)) + "\t" + matches);
        }
    }

    public static void Main()
    {
        var east = typeof(Projects.Route<,>);
        var west = typeof(West::Projects.Route<,>);
        if (east == west || east.Module == west.Module || east.FullName != west.FullName ||
            east.MetadataToken != west.MetadataToken ||
            east.GetMethod("Invoke")!.MetadataToken != west.GetMethod("Invoke")!.MetadataToken)
            throw new InvalidDataException("Expected colliding delegate TypeDef and Invoke MethodDef rows");
        Inspect();
        foreach (var type in new[] { typeof(Projects.Router), typeof(West::Projects.Router) })
            foreach (var method in type.GetMethods())
                if (method.DeclaringType == type && method.IsGenericMethod)
                    Console.WriteLine("#\t" + type.Assembly.GetName().Name + "\t" + method.Name +
                                      "\t" + method.MetadataToken);
        foreach (var method in typeof(Probe).GetMethods())
        {
            if (!method.IsStatic || method.ReturnType != typeof(int)) continue;
            var fn = (Seed)method.CreateDelegate(typeof(Seed));
            Console.Write("Probe\t" + method.Name);
            foreach (var x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + fn(x));
            Console.WriteLine();
        }
    }
}
