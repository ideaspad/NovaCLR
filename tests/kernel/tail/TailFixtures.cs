using System;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Security.Cryptography;

// The isolated reference process only invokes the explicitly selected
// positive methods and the three safe no. probes. No debugger interaction.
internal static class TailFixtures
{
    private static void Oracle()
    {
        if (Environment.Version.ToString() != "10.0.14")
            throw new InvalidOperationException("wrong framework patch");
        var type = Assembly.LoadFrom("Transfers.dll").GetType("Coverage.Probes", throwOnError: true);
        foreach (string line in File.ReadLines("oracle.txt"))
        {
            var fields = line.Split(' ');
            var method = type.GetMethod(fields[0]);
            string value;
            try
            {
                value = method.Invoke(null, new object[] { int.Parse(fields[1]) }).ToString();
            }
            catch (TargetInvocationException e)
            {
                value = e.InnerException.GetType().FullName;
            }
            Console.WriteLine($"{fields[0]} {method.MetadataToken} {fields[1]} {value}");
        }
    }

    private static void Main(string[] args)
    {
        if (args.Length != 0)
        {
            Oracle();
            return;
        }
        var guid = new Guid(SHA256.HashData(File.ReadAllBytes("methods.tsv")).AsSpan(0, 16));
        var m = new MetadataBuilder();
        var stream = new BlobBuilder();
        stream.WriteInt32(0);
        StringHandle Text(string s) => m.GetOrAddString(s);
        BlobHandle Blob(string s) => m.GetOrAddBlob(Convert.FromHexString(s));
        m.AddModule(0, Text("Transfers.dll"), m.GetOrAddGuid(guid), default, default);
        m.AddAssembly(Text("Transfers"), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
        var runtime = m.AddAssemblyReference(Text("System.Runtime"), new Version(10, 0, 0, 0), default,
            Blob("B03F5F7F11D50A3A"), 0, default);
        var obj = m.AddTypeReference(runtime, Text("System"), Text("Object"));
        m.AddTypeReference(runtime, Text("System"), Text("Int32"));
        m.AddTypeReference(runtime, Text("System"), Text("Exception"));
        m.AddMemberReference(obj, Text(".ctor"), Blob("200001"));
        var fields = MetadataTokens.FieldDefinitionHandle(1);
        m.AddTypeDefinition(0, default, Text("<Module>"), default, fields, MetadataTokens.MethodDefinitionHandle(1));
        const TypeAttributes type = TypeAttributes.Public | TypeAttributes.BeforeFieldInit;
        m.AddTypeDefinition(type, Text("Coverage"), Text("Node"), obj, fields, MetadataTokens.MethodDefinitionHandle(1));
        m.AddTypeDefinition(type | TypeAttributes.Abstract | TypeAttributes.Sealed, Text("Coverage"),
            Text("Probes"), obj, fields, MetadataTokens.MethodDefinitionHandle(3));
        foreach (string line in File.ReadAllLines("methods.tsv"))
        {
            string[] f = line.Split('\t');
            var flags = f[0] switch {
                ".ctor" => MethodAttributes.RTSpecialName | MethodAttributes.SpecialName,
                "Value" => MethodAttributes.Virtual | MethodAttributes.NewSlot,
                _ => MethodAttributes.Static
            };
            byte[] bytes = Convert.FromHexString(f[2]);
            stream.Align(4);
            int offset = stream.Count;
            stream.WriteUInt16((ushort)(f[3].Length == 0 ? 0x3013 : 0x301B));
            stream.WriteUInt16(8);
            stream.WriteInt32(bytes.Length);
            stream.WriteInt32(0);
            stream.WriteBytes(bytes);
            if (f[3].Length != 0)
            {
                stream.Align(4);
                stream.WriteBytes(Convert.FromHexString(f[3]));
            }
            m.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.HideBySig | flags,
                MethodImplAttributes.IL, Text(f[0]), Blob(f[1]), offset, MetadataTokens.ParameterHandle(1));
        }
        var pe = new ManagedPEBuilder(
            new PEHeaderBuilder(imageCharacteristics: Characteristics.ExecutableImage | Characteristics.Dll),
            new MetadataRootBuilder(m), stream, flags: CorFlags.ILOnly,
            deterministicIdProvider: _ => new BlobContentId(guid, 0x12345678));
        var output = new BlobBuilder();
        pe.Serialize(output);
        File.WriteAllBytes("Transfers.dll", output.ToArray());
        using var reader = new PEReader(File.OpenRead("Transfers.dll"));
        MetadataReader metadata = reader.GetMetadataReader();
        foreach (var handle in metadata.MethodDefinitions)
        {
            var def = metadata.GetMethodDefinition(handle);
            var body = reader.GetMethodBody(def.RelativeVirtualAddress);
            Console.WriteLine($"{metadata.GetString(def.Name)}\t{MetadataTokens.GetToken(handle)}\t" +
                $"{Convert.ToHexString(metadata.GetBlobBytes(def.Signature))}\t" +
                $"{Convert.ToHexString(body.GetILBytes())}\t{body.ExceptionRegions.Length}");
        }
    }
}
