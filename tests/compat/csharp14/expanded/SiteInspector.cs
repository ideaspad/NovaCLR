using System;
using System.IO;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

static class SiteInspector
{
    static int Main(string[] args)
    {
        if (args.Length != 1) return 1;
        byte[] bytes = File.ReadAllBytes(args[0]);
        using var stream = new MemoryStream(bytes);
        using var pe = new PEReader(stream);
        var mr = pe.GetMetadataReader();

        int mdStart = pe.PEHeaders.MetadataStartOffset;
        // Find MethodDef table file offset via MetadataReader: we locate by matching exact row bytes or via RVA!
        foreach (var h in mr.MethodDefinitions)
        {
            var md = mr.GetMethodDefinition(h);
            var decl = mr.GetTypeDefinition(md.GetDeclaringType());
            string typeName = mr.GetString(decl.Name);
            string methName = mr.GetString(md.Name);
            int token = MetadataTokens.GetToken(h);
            int rva = md.RelativeVirtualAddress;
            string ilHex = "";
            if (rva != 0)
            {
                var body = pe.GetMethodBody(rva);
                ilHex = Convert.ToHexString(body.GetILBytes());
            }
            if (typeName == "GenericFieldBox`1" || typeName == "Cs14Cases")
            {
                Console.WriteLine($"METHOD\t{typeName}::{methName}\t{token:X8}\t{(ushort)md.Attributes:X4}\t{rva:X8}\t{ilHex}");
            }
        }
        int mrCount = mr.GetTableRowCount(TableIndex.MemberRef);
        for (int row = 1; row <= mrCount; row++)
        {
            var h = MetadataTokens.MemberReferenceHandle(row);
            var mref = mr.GetMemberReference(h);
            string name = mr.GetString(mref.Name);
            string sigHex = Convert.ToHexString(mr.GetBlobBytes(mref.Signature));
            string parentDesc = "";
            if (mref.Parent.Kind == HandleKind.TypeSpecification)
            {
                var ts = mr.GetTypeSpecification((TypeSpecificationHandle)mref.Parent);
                parentDesc = "TS:" + Convert.ToHexString(mr.GetBlobBytes(ts.Signature));
            }
            else if (mref.Parent.Kind == HandleKind.TypeReference)
            {
                var tr = mr.GetTypeReference((TypeReferenceHandle)mref.Parent);
                parentDesc = "TR:" + mr.GetString(tr.Namespace) + "." + mr.GetString(tr.Name);
            }
            Console.WriteLine($"MREF\t{MetadataTokens.GetToken(h):X8}\t{parentDesc}\t{name}\t{sigHex}");
        }
        // Emit MethodDef table metadata offset by finding the unique RVA+ImplFlags+Flags pattern for GenericFieldBox`1::set_Item
        Console.WriteLine($"MDSTART\t{mdStart}");
        return 0;
    }
}
