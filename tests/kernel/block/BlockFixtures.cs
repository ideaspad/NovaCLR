using System;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Security.Cryptography;

// Deterministic IL-only assembly, never loaded as executable by the SDK.
internal static class BlockFixtures
{
    private static void Main()
    {
        var guid = new Guid(SHA256.HashData(File.ReadAllBytes("methods.tsv")).AsSpan(0, 16));
        var m = new MetadataBuilder();
        var stream = new BlobBuilder();
        stream.WriteInt32(0);
        StringHandle Text(string s) => m.GetOrAddString(s);
        BlobHandle Blob(string s) => m.GetOrAddBlob(Convert.FromHexString(s));
        m.AddModule(0, Text("BlockTests.dll"), m.GetOrAddGuid(guid), default, default);
        m.AddAssembly(Text("BlockTests"), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
        var runtime = m.AddAssemblyReference(Text("System.Runtime"), new Version(10, 0, 0, 0), default,
            Blob("B03F5F7F11D50A3A"), 0, default);
        var obj = m.AddTypeReference(runtime, Text("System"), Text("Object"));
        m.AddTypeReference(runtime, Text("System"), Text("Int32"));
        var valueType = m.AddTypeReference(runtime, Text("System"), Text("ValueType"));
        m.AddMemberReference(obj, Text(".ctor"), Blob("200001"));
        m.AddTypeDefinition(0, default, Text("<Module>"), default,
            MetadataTokens.FieldDefinitionHandle(1), MetadataTokens.MethodDefinitionHandle(1));
        const TypeAttributes type = TypeAttributes.Public | TypeAttributes.BeforeFieldInit;
        m.AddTypeDefinition(type, Text("Coverage"), Text("Node"), obj,
            MetadataTokens.FieldDefinitionHandle(1), MetadataTokens.MethodDefinitionHandle(1));
        m.AddTypeDefinition(type | TypeAttributes.Sealed | TypeAttributes.SequentialLayout,
            Text("Coverage"), Text("Cell"), valueType,
            MetadataTokens.FieldDefinitionHandle(2), MetadataTokens.MethodDefinitionHandle(2));
        m.AddTypeDefinition(type | TypeAttributes.Abstract | TypeAttributes.Sealed, Text("Coverage"),
            Text("Probes"), obj, MetadataTokens.FieldDefinitionHandle(3), MetadataTokens.MethodDefinitionHandle(2));
        m.AddFieldDefinition(FieldAttributes.Public, Text("Number"), Blob("0608"));
        m.AddFieldDefinition(FieldAttributes.Public, Text("Item"), Blob("061208"));

        void Add(string name, string signature, MethodAttributes flags, string hex, string locals, bool init)
        {
            byte[] bytes = Convert.FromHexString(hex);
            stream.Align(4);
            int offset = stream.Count;
            stream.WriteUInt16((ushort)(init ? 0x3013 : 0x3003));
            stream.WriteUInt16(8);
            stream.WriteInt32(bytes.Length);
            stream.WriteInt32(locals.Length == 0 ? 0 : MetadataTokens.GetToken(m.AddStandaloneSignature(Blob(locals))));
            stream.WriteBytes(bytes);
            m.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.HideBySig | flags,
                MethodImplAttributes.IL, Text(name), Blob(signature), offset, MetadataTokens.ParameterHandle(1));
        }
        Add(".ctor", "200001", MethodAttributes.RTSpecialName | MethodAttributes.SpecialName, "02280100000A2A", "", true);
        foreach (string row in File.ReadAllLines("methods.tsv"))
        {
            string[] f = row.Split('\t');
            Add(f[0], "00010808", MethodAttributes.Static, f[1], f[2], f[3] == "1");
        }
        var pe = new ManagedPEBuilder(
            new PEHeaderBuilder(imageCharacteristics: Characteristics.ExecutableImage | Characteristics.Dll),
            new MetadataRootBuilder(m), stream, flags: CorFlags.ILOnly,
            deterministicIdProvider: _ => new BlobContentId(guid, 0x12345678));
        var output = new BlobBuilder();
        pe.Serialize(output);
        File.WriteAllBytes("Coverage.dll", output.ToArray());
        using var reader = new PEReader(File.OpenRead("Coverage.dll"));
        MetadataReader metadata = reader.GetMetadataReader();
        foreach (var handle in metadata.MethodDefinitions)
        {
            var def = metadata.GetMethodDefinition(handle);
            var body = reader.GetMethodBody(def.RelativeVirtualAddress);
            string locals = body.LocalSignature.IsNil ? "" :
                Convert.ToHexString(metadata.GetBlobBytes(metadata.GetStandaloneSignature(body.LocalSignature).Signature));
            Console.WriteLine($"{metadata.GetString(def.Name)}\t{MetadataTokens.GetToken(handle)}\t" +
                $"{Convert.ToHexString(body.GetILBytes())}\t{locals}\t{(body.LocalVariablesInitialized ? 1 : 0)}");
        }
    }
}
