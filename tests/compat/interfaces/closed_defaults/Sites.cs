using System;
using System.IO;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

// Read offsets and identities only from the original C# assembly.
internal static class Sites
{
    public static void Read()
    {
        using var stream = File.OpenRead(typeof(DefaultApp).Assembly.Location);
        using var pe = new PEReader(stream);
        var reader = pe.GetMetadataReader();
        if (reader.GetTableRowSize(TableIndex.MethodImpl) != 6)
            throw new InvalidOperationException("unexpected MethodImpl layout");
        foreach (var handle in reader.TypeDefinitions)
        {
            var type = reader.GetTypeDefinition(handle);
            string name = reader.GetString(type.Name);
            foreach (var row in type.GetMethodImplementations())
            {
                var impl = reader.GetMethodImplementation(row);
                var member = reader.GetMemberReference((MemberReferenceHandle)impl.MethodDeclaration);
                int pos = pe.PEHeaders.MetadataStartOffset + reader.GetTableMetadataOffset(TableIndex.MethodImpl)
                        + (MetadataTokens.GetRowNumber(row) - 1) * 6;
                Console.WriteLine($"MAP {name} {reader.GetString(member.Name)} {pos} " +
                    $"{MetadataTokens.GetToken(impl.MethodBody):X8} {MetadataTokens.GetToken(impl.MethodDeclaration):X8} " +
                    $"{MetadataTokens.GetToken(member.Parent):X8}");
            }
            if (name != "DefaultApp" && name != "Offset`1") continue;
            foreach (var row in type.GetMethods())
            {
                var method = reader.GetMethodDefinition(row);
                var label = reader.GetString(method.Name);
                if (label == "Main") continue;
                if (name != "DefaultApp") label = name + "." + label;
                var il = pe.GetMethodBody(method.RelativeVirtualAddress).GetILBytes()!;
                Console.WriteLine($"BODY {label} {Convert.ToHexString(il)}");
                if (il.Length < 6 || il[^6] != 0x6F || il[^2] != 0x2B) continue;
                var token = BitConverter.ToInt32(il, il.Length - 5);
                var methodSpec = (MethodSpecificationHandle)MetadataTokens.EntityHandle(token);
                var spec = reader.GetMethodSpecification(methodSpec);
                int stride = reader.GetTableRowSize(TableIndex.MethodSpec);
                if (stride != 4) throw new InvalidOperationException("unexpected MethodSpec layout");
                int pos = pe.PEHeaders.MetadataStartOffset + reader.GetTableMetadataOffset(TableIndex.MethodSpec)
                        + (MetadataTokens.GetRowNumber(methodSpec) - 1) * stride + 2;
                Console.WriteLine($"SPEC {label} {pos} {MetadataTokens.GetHeapOffset(spec.Signature)} " +
                    Convert.ToHexString(reader.GetBlobBytes(spec.Signature)));
            }
        }
    }
}
