using System;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using Selection;

// The reference process only opens the original compiled images.
internal static class Sites
{
    public static void Read()
    {
        var image = typeof(SelectorApp).Assembly;
        using var stream = File.OpenRead(image.Location);
        using var pe = new PEReader(stream);
        var reader = pe.GetMetadataReader();
        int Position(TableIndex table, int row) =>
            pe.PEHeaders.MetadataStartOffset + reader.GetTableMetadataOffset(table)
                + (row - 1) * reader.GetTableRowSize(table);

        foreach (var handle in reader.MethodDefinitions)
        {
            var method = reader.GetMethodDefinition(handle);
            var owner = reader.GetTypeDefinition(method.GetDeclaringType());
            var type = reader.GetString(owner.Name);
            var name = reader.GetString(method.Name);
            if (type == "Right" && name == "Pick")
            {
                foreach (var p in method.GetGenericParameters())
                {
                    int param = Position(TableIndex.GenericParam, MetadataTokens.GetRowNumber(p)) + 2;
                    int flags = Position(TableIndex.MethodDef, MetadataTokens.GetRowNumber(handle)) + 6;
                    Console.WriteLine($"PARAM {param} {flags} {Convert.ToHexString(reader.GetBlobBytes(method.Signature))}");
                }
            }
            if ((type != "SelectorApp" && type != "Right") || name == "Main" || name == "Pick") continue;
            var il = pe.GetMethodBody(method.RelativeVirtualAddress).GetILBytes()!;
            Console.WriteLine($"BODY {type}.{name} {Convert.ToHexString(il)}");
        }
        for (int i = 1; i <= reader.GetTableRowCount(TableIndex.MethodSpec); i++)
        {
            var handle = MetadataTokens.MethodSpecificationHandle(i);
            var spec = reader.GetMethodSpecification(handle);
            if (spec.Method.Kind != HandleKind.MemberReference) continue;
            var member = reader.GetMemberReference((MemberReferenceHandle)spec.Method);
            if (reader.GetString(member.Name) != "Pick" || member.Parent.Kind != HandleKind.TypeSpecification)
                continue;
            var token = MetadataTokens.GetToken(handle);
            var target = image.ManifestModule.ResolveMethod(token)!;
            var type = target.DeclaringType!;
            if (type.GetGenericTypeDefinition() != typeof(Selector<>))
                throw new InvalidOperationException("wrong projected base");
            var owner = type.GetGenericArguments()[0].Name;
            var argument = target.GetGenericArguments()[0].Name;
            var signature = Convert.ToHexString(reader.GetBlobBytes(member.Signature));
            Console.WriteLine($"SPEC {token:X8} {MetadataTokens.GetToken(spec.Method):X8} {owner} {argument} {signature}");
        }
    }
}
