using System;
using System.IO;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

internal static class Sites
{
    public static void Read()
    {
        using var stream = File.OpenRead(typeof(DerivedApp).Assembly.Location);
        using var pe = new PEReader(stream);
        var md = pe.GetMetadataReader();
        int Offset(TableIndex table, int rid) => pe.PEHeaders.MetadataStartOffset + md.GetTableMetadataOffset(table)
            + (rid - 1) * md.GetTableRowSize(table);
        foreach (var h in md.TypeDefinitions)
        {
            var t = md.GetTypeDefinition(h);
            var owner = md.GetString(t.Name);
            foreach (var mh in t.GetMethods())
            {
                var m = md.GetMethodDefinition(mh);
                if (m.RelativeVirtualAddress == 0) continue;
                var name = md.GetString(m.Name);
                var code = pe.GetMethodBody(m.RelativeVirtualAddress).GetILBytes()!;
                foreach (var gh in m.GetGenericParameters())
                {
                    var parameter = md.GetGenericParameter(gh);
                    int row = Offset(TableIndex.GenericParam, MetadataTokens.GetRowNumber(gh));
                    Console.WriteLine($"PARAM {owner}.{name}.{parameter.Index} {row} {(int)parameter.Attributes:X4}");
                }
                int flags = Offset(TableIndex.MethodDef, MetadataTokens.GetRowNumber(mh)) + 6;
                Console.WriteLine($"METHOD {owner}.{name} {MetadataTokens.GetToken(mh):X8} {flags} " +
                                  $"{(int)m.Attributes:X4} {Convert.ToHexString(md.GetBlobBytes(m.Signature))} " +
                                  Convert.ToHexString(code));
            }
        }
        for (int i = 1; i <= md.GetTableRowCount(TableIndex.MethodSpec); ++i)
        {
            var item = md.GetMethodSpecification(MetadataTokens.MethodSpecificationHandle(i));
            Console.WriteLine($"SPEC {0x2b000000+i:X8} {MetadataTokens.GetToken(item.Method):X8} " +
                              Convert.ToHexString(md.GetBlobBytes(item.Signature)));
        }

        for (int i = 1; i <= md.GetTableRowCount(TableIndex.TypeSpec); ++i)
        {
            var spec = md.GetTypeSpecification(MetadataTokens.TypeSpecificationHandle(i));
            var reader = md.GetBlobReader(spec.Signature);
            if (reader.RemainingBytes < 4 || reader.ReadByte() != 0x15 || reader.ReadByte() != 0x12) continue;
            var head = reader.ReadTypeHandle();
            if (head.Kind != HandleKind.TypeReference && head.Kind != HandleKind.TypeDefinition) continue;
            var owner = head.Kind == HandleKind.TypeDefinition
                ? md.GetString(md.GetTypeDefinition((TypeDefinitionHandle)head).Name)
                : md.GetString(md.GetTypeReference((TypeReferenceHandle)head).Name);
            var args = Convert.ToHexString(reader.ReadBytes(reader.RemainingBytes));
            Console.WriteLine($"OWNER {owner} {i} {args}");
        }

        foreach (var h in md.MemberReferences)
        {
            var item = md.GetMemberReference(h);
            if (item.Parent.Kind != HandleKind.TypeSpecification) continue;
            var spec = md.GetTypeSpecification((TypeSpecificationHandle)item.Parent);
            var reader = md.GetBlobReader(spec.Signature);
            if (reader.ReadByte() != 0x15 || reader.ReadByte() != 0x12) continue;
            var head = reader.ReadTypeHandle();
            if (reader.ReadCompressedInteger() is not (1 or 2)) continue;
            var owner = head.Kind == HandleKind.TypeDefinition
                ? md.GetString(md.GetTypeDefinition((TypeDefinitionHandle)head).Name)
                : md.GetString(md.GetTypeReference((TypeReferenceHandle)head).Name);
            var argument = Convert.ToHexString(reader.ReadBytes(reader.RemainingBytes));
            var tag = item.GetKind() == MemberReferenceKind.Field ? "FIELD" : "CALL";
            Console.WriteLine($"{tag} {owner}.{md.GetString(item.Name)}.{argument} {MetadataTokens.GetToken(h):X8}");
        }

        using var other = File.OpenRead(typeof(Projected.Ledger<>).Assembly.Location);
        using var dependency = new PEReader(other);
        var lib = dependency.GetMetadataReader();
        int Position(TableIndex table, int row) => dependency.PEHeaders.MetadataStartOffset
            + lib.GetTableMetadataOffset(table) + (row - 1) * lib.GetTableRowSize(table);
        foreach (var h in lib.TypeDefinitions)
        {
            var t = lib.GetTypeDefinition(h);
            var owner = lib.GetString(t.Name);
            foreach (var f in t.GetFields())
            {
                var field = lib.GetFieldDefinition(f);
                var pos = Position(TableIndex.Field, MetadataTokens.GetRowNumber(f));
                Console.WriteLine($"LIB {owner}.{lib.GetString(field.Name)} {pos} {(int)field.Attributes:X4}");
            }
            foreach (var m in t.GetMethods())
            {
                var method = lib.GetMethodDefinition(m);
                var name = lib.GetString(method.Name);
                var pos = Position(TableIndex.MethodDef, MetadataTokens.GetRowNumber(m)) + 6;
                Console.WriteLine($"LIB {owner}.{name} {pos} {(int)method.Attributes:X4}");
                foreach (var gh in method.GetGenericParameters())
                {
                    var parameter = lib.GetGenericParameter(gh);
                    int flags = Position(TableIndex.GenericParam, MetadataTokens.GetRowNumber(gh)) + 2;
                    Console.WriteLine($"LIB {owner}.{name}.{parameter.Index} {flags} {(int)parameter.Attributes:X4}");
                }
            }
        }
    }
}
