extern alias West;

using System;
using System.IO;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

// Read each owner TypeSpec, open MemberRef and MethodSpec from the PE.
// The independent .NET run supplies values and definition tokens.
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
            if (member.Parent.Kind == HandleKind.TypeSpecification)
            {
                var specType = reader.GetTypeSpecification((TypeSpecificationHandle)member.Parent);
                var blob = reader.GetBlobReader(specType.Signature);
                if (blob.ReadByte() != 21 || blob.ReadByte() != 18) continue;
                var owner = reader.GetTypeReference((TypeReferenceHandle)blob.ReadTypeHandle());
                if (reader.GetString(owner.Namespace) != "Projects") continue;
                var origin = reader.GetAssemblyReference((AssemblyReferenceHandle)owner.ResolutionScope);
                Console.WriteLine("@\t" + i + "\t" + reader.GetString(origin.Name) + "\t" +
                                  reader.GetString(owner.Name) + "\t" +
                                  Convert.ToHexString(blob.ReadBytes(blob.RemainingBytes)) + "\t" + name + "\t" +
                                  Convert.ToHexString(reader.GetBlobBytes(member.Signature)) + "\t" +
                                  Convert.ToHexString(reader.GetBlobBytes(spec.Signature)));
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

    private static void CollectToken(Type owner)
    {
        using var input = File.OpenRead(owner.Assembly.Location);
        using var pe = new PEReader(input);
        var reader = pe.GetMetadataReader();
        foreach (var handle in reader.MemberReferences)
        {
            var member = reader.GetMemberReference(handle);
            if (member.Parent.Kind != HandleKind.TypeReference || reader.GetString(member.Name) != "Collect")
                continue;
            var type = reader.GetTypeReference((TypeReferenceHandle)member.Parent);
            var assembly = reader.GetAssemblyReference((AssemblyReferenceHandle)type.ResolutionScope);
            if (reader.GetString(type.Namespace) != "System" || reader.GetString(type.Name) != "GC" ||
                reader.GetString(assembly.Name) != "System.Runtime" ||
                Convert.ToHexString(reader.GetBlobBytes(member.Signature)) != "000001")
                throw new InvalidDataException();
            Console.WriteLine("~\t" + owner.Assembly.GetName().Name + "\t" + MetadataTokens.GetToken(handle));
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
        CollectToken(typeof(Probe));
        CollectToken(typeof(Projects.Mailbox<>));
        CollectToken(typeof(West::Projects.Mailbox<>));
        foreach (var type in new[] { typeof(Projects.Mailbox<>), typeof(West::Projects.Mailbox<>),
                                     typeof(Projects.Open<>), typeof(Projects.PlainOwner<>) })
            foreach (var method in type.GetMethods())
                if (method.DeclaringType == type && method.IsGenericMethod)
                    Console.WriteLine("#\t" + type.Assembly.GetName().Name + "\t" + type.Name +
                                      "\t" + method.Name + "\t" + method.MetadataToken);
        foreach (var method in typeof(Probe).GetMethods())
        {
            if (!method.IsStatic || method.ReturnType != typeof(int)) continue;
            Console.WriteLine("#\tInspect\tProbe\t" + method.Name + "\t" + method.MetadataToken);
            // Every method group in this fixture takes a MethodSpec address
            // immediately followed by its delegate constructor.
            var body = method.GetMethodBody()!.GetILAsByteArray()!;
            for (int j = 0; j + 10 < body.Length; ++j)
            {
                if (body[j] != 0xfe || (body[j + 1] != 6 && body[j + 1] != 7) ||
                    body[j + 5] != 0x2b || body[j + 6] != 0x73) continue;
                Console.WriteLine("&\t" + method.Name + "\t" + j + "\t" + body[j + 1] + "\t" +
                                  BitConverter.ToInt32(body, j + 2));
            }
            var fn = (Seed)method.CreateDelegate(typeof(Seed));
            Console.Write("Probe\t" + method.Name);
            foreach (var x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + fn(x));
            Console.WriteLine();
        }
    }
}
