using System;
using System.IO;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

internal static class Sites
{
    public static void Read()
    {
        using var stream = File.OpenRead(typeof(ChainApp).Assembly.Location);
        using var pe = new PEReader(stream);
        var md = pe.GetMetadataReader();
        int Offset(TableIndex table, int rid) => pe.PEHeaders.MetadataStartOffset + md.GetTableMetadataOffset(table)
            + (rid - 1) * md.GetTableRowSize(table);
        foreach (var h in md.TypeDefinitions)
        {
            var t = md.GetTypeDefinition(h);
            var owner = md.GetString(t.Name);
            foreach (var ih in t.GetMethodImplementations())
            {
                var mi = md.GetMethodImplementation(ih);
                int at = Offset(TableIndex.MethodImpl, MetadataTokens.GetRowNumber(ih));
                Console.WriteLine($"MAP {owner} {at} {MetadataTokens.GetToken(mi.MethodBody):X8} " +
                                  $"{MetadataTokens.GetToken(mi.MethodDeclaration):X8}");
            }
            foreach (var mh in t.GetMethods())
            {
                var m = md.GetMethodDefinition(mh);
                if (m.RelativeVirtualAddress == 0) continue;
                var name = md.GetString(m.Name);
                var code = pe.GetMethodBody(m.RelativeVirtualAddress).GetILBytes()!;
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
    }
}
