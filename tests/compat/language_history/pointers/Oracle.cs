using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Security.Cryptography;
using System.Text.Json;

// Only the original compiler output is invoked on .NET. File offsets from
// PEReader identify the exact metadata or instruction edited by the verifier.
byte[] image = File.ReadAllBytes("Pointers.dll");
using var pe = new PEReader(new MemoryStream(image));
var metadata = pe.GetMetadataReader();
var start = pe.PEHeaders.MetadataStartOffset;
var blobStart = start + metadata.GetHeapMetadataOffset(HeapIndex.Blob);
object Signature(BlobHandle handle)
{
    byte[] bytes = metadata.GetBlobBytes(handle);
    int prefix = bytes.Length < 128 ? 1 : bytes.Length < 16384 ? 2 : 4;
    int offset = blobStart + MetadataTokens.GetHeapOffset(handle) + prefix;
    if (!image.AsSpan(offset, bytes.Length).SequenceEqual(bytes))
        throw new InvalidDataException("Blob offset disagrees with PEReader");
    return new { offset, hex = Convert.ToHexString(bytes) };
}

var methods = new Dictionary<string, object>();
foreach (var handle in metadata.MethodDefinitions)
{
    var method = metadata.GetMethodDefinition(handle);
    var body = pe.GetMethodBody(method.RelativeVirtualAddress);
    var section = pe.PEHeaders.SectionHeaders[pe.PEHeaders.GetContainingSectionIndex(method.RelativeVirtualAddress)];
    int raw = section.PointerToRawData + method.RelativeVirtualAddress - section.VirtualAddress;
    int offset = raw + ((image[raw] & 3) == 2 ? 1 : (image[raw + 1] >> 4) * 4);
    var bytes = body.GetILBytes()!;
    if (!image.AsSpan(offset, bytes.Length).SequenceEqual(bytes))
        throw new InvalidDataException("IL offset disagrees with PEReader");
    var parameters = method.GetParameters().Select(p => new {
        offset = start + metadata.GetTableMetadataOffset(TableIndex.Param) +
            (MetadataTokens.GetRowNumber(p) - 1) * metadata.GetTableRowSize(TableIndex.Param),
        flags = (int)metadata.GetParameter(p).Attributes,
        index = metadata.GetParameter(p).SequenceNumber,
    });
    methods.Add(metadata.GetString(method.Name), new {
        token = MetadataTokens.GetToken(handle),
        signature = Signature(method.Signature),
        parameters,
        locals = body.LocalSignature.IsNil ? 0 : MetadataTokens.GetToken(body.LocalSignature),
        il = new { offset, hex = Convert.ToHexString(bytes) },
    });
}
var signatures = new Dictionary<int, object>();
for (int i = 1; i <= metadata.GetTableRowCount(TableIndex.StandAloneSig); ++i)
{
    var handle = MetadataTokens.StandaloneSignatureHandle(i);
    signatures.Add(MetadataTokens.GetToken(handle), Signature(metadata.GetStandaloneSignature(handle).Signature));
}
var types = metadata.TypeReferences.ToDictionary(h =>
{
    var type = metadata.GetTypeReference(h);
    return metadata.GetString(type.Namespace) + "." + metadata.GetString(type.Name);
}, h => (MetadataTokens.GetRowNumber(h) << 2) | 1);
var test = Assembly.Load(image).GetType("Language14", true)!;
var results = test.GetMethods(BindingFlags.Static | BindingFlags.Public | BindingFlags.DeclaredOnly)
    .ToDictionary(m => m.Name, m => m.CreateDelegate<Func<int>>()());
Console.WriteLine(JsonSerializer.Serialize(new {
    runtime = Environment.Version.ToString(),
    architecture = System.Runtime.InteropServices.RuntimeInformation.ProcessArchitecture.ToString(),
    sha256 = Convert.ToHexString(SHA256.HashData(image)),
    mvid = test.Module.ModuleVersionId,
    methods, signatures, types, results,
}));
