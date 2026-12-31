using System;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Security.Cryptography;

// A data producer only. No test assembly is loaded into or executed by the SDK.
internal static class ManagedFixtures
{
    private static void Main(string[] args)
    {
        if (args.Length > 0)
        {
            // Cross-check candidate-reported bodies against their exact
            // defining image and MethodDef, including framework callees.
            foreach (string line in File.ReadLines("observed.tsv"))
            {
                var fields = line.Split('\t');
                if (fields[0] != "method") continue;
                int image = int.Parse(fields[3]);
                string path = image == 0 && fields[1].StartsWith("M", StringComparison.Ordinal) ?
                    "Coverage.dll" : args[image];
                using var source = new PEReader(File.OpenRead(path));
                var row = (MethodDefinitionHandle)MetadataTokens.EntityHandle(int.Parse(fields[4]));
                var method = source.GetMetadataReader().GetMethodDefinition(row);
                var actual = source.GetMethodBody(method.RelativeVirtualAddress);
                if (Convert.ToHexString(actual.GetILBytes()) != fields[5])
                    throw new InvalidDataException("Source body mismatch: " + fields[1]);
            }
            return;
        }
        var rows = File.ReadAllLines("methods.tsv");
        var guid = new Guid(SHA256.HashData(File.ReadAllBytes("methods.tsv")).AsSpan(0, 16));
        var m = new MetadataBuilder();
        var stream = new BlobBuilder();
        stream.WriteInt32(0);
        StringHandle Text(string s) => m.GetOrAddString(s);
        BlobHandle Blob(string s) => m.GetOrAddBlob(Convert.FromHexString(s));
        m.AddModule(0, Text("Coverage.dll"), m.GetOrAddGuid(guid), default, default);
        m.AddAssembly(Text("Coverage"), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
        var runtime = m.AddAssemblyReference(Text("System.Runtime"), new Version(10, 0, 0, 0), default,
            Blob("B03F5F7F11D50A3A"), 0, default);
        foreach (string name in new[] { "Object", "Exception", "Int32", "SByte", "Byte", "Int16",
                                        "UInt16", "UInt32", "Int64", "IntPtr", "Single", "Double" })
            m.AddTypeReference(runtime, Text("System"), Text(name));
        var obj = MetadataTokens.TypeReferenceHandle(1);
        m.AddMemberReference(obj, Text(".ctor"), Blob("200001"));
        m.AddMemberReference(MetadataTokens.MethodDefinitionHandle(4), Text("Varargs"), Blob("05010808"));
        m.AddTypeReference(runtime, Text("System"), Text("Func`1")); // TypeRef 13
        var func = m.AddTypeSpecification(Blob("1512350108")); // Func<int>
        m.AddMemberReference(func, Text(".ctor"), Blob("2002011C18"));
        m.AddMemberReference(func, Text("Invoke"), Blob("20001300"));
        m.AddTypeReference(runtime, Text("System"), Text("Span`1")); // TypeRef 14
        var chars = m.AddTypeSpecification(Blob("1511390103"));
        m.AddMemberReference(chars, Text(".ctor"), Blob("2002010F0108"));
        m.AddMemberReference(chars, Text("get_Length"), Blob("200008"));
        m.AddTypeReference(runtime, Text("System.Runtime.CompilerServices"), Text("IsVolatile")); // 15
        var gc = m.AddTypeReference(runtime, Text("System"), Text("GC")); // 16
        m.AddMemberReference(gc, Text("Collect"), Blob("000001")); // 7
        m.AddStandaloneSignature(Blob("00010808"));
        m.GetOrAddUserString("nova");
        m.AddTypeDefinition(0, default, Text("<Module>"), default,
            MetadataTokens.FieldDefinitionHandle(1), MetadataTokens.MethodDefinitionHandle(1));
        const TypeAttributes type = TypeAttributes.Public | TypeAttributes.BeforeFieldInit;
        m.AddTypeDefinition(type, Text("Coverage"), Text("Box"), obj,
            MetadataTokens.FieldDefinitionHandle(1), MetadataTokens.MethodDefinitionHandle(1));
        m.AddTypeDefinition(type | TypeAttributes.Abstract | TypeAttributes.Sealed, Text("Coverage"),
            Text("Probes"), obj, MetadataTokens.FieldDefinitionHandle(2), MetadataTokens.MethodDefinitionHandle(3));
        m.AddFieldDefinition(FieldAttributes.Public, Text("ValueField"), Blob("0608"));
        m.AddFieldDefinition(FieldAttributes.Public | FieldAttributes.Static, Text("Shared"), Blob("0608"));
        m.AddFieldDefinition(FieldAttributes.Public | FieldAttributes.Static, Text("Published"),
            Blob("061F3D1208")); // modreq(IsVolatile) class Coverage.Box

        void Add(string name, string signature, MethodAttributes flags, string hex,
                 string locals = "", string clauses = "")
        {
            byte[] bytes = Convert.FromHexString(hex);
            stream.Align(4);
            int offset = stream.Count;
            stream.WriteUInt16((ushort)(clauses.Length == 0 ? 0x3013 : 0x301B));
            stream.WriteUInt16(8);
            stream.WriteInt32(bytes.Length);
            stream.WriteInt32(locals.Length == 0 ? 0 : MetadataTokens.GetToken(m.AddStandaloneSignature(Blob(locals))));
            stream.WriteBytes(bytes);
            if (clauses.Length != 0)
            {
                stream.Align(4);
                stream.WriteBytes(Convert.FromHexString(clauses));
            }
            m.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.HideBySig | flags,
                MethodImplAttributes.IL, Text(name), Blob(signature), offset, MetadataTokens.ParameterHandle(1));
        }
        Add(".ctor", "200001", MethodAttributes.RTSpecialName | MethodAttributes.SpecialName, "02280100000A2A");
        Add("Value", "200008", MethodAttributes.Virtual | MethodAttributes.NewSlot, "1D2A");
        Add("Identity", "00010808", MethodAttributes.Static, "022A");
        Add("Varargs", "05010808", MethodAttributes.Static, "FE0026022A");
        foreach (string row in rows)
        {
            string[] fields = row.Split('\t');
            Add(fields[0], "00010808", MethodAttributes.Static, fields[1], fields[2], fields[3]);
        }
        // Row 146 must match M29Indirect in bodies.py.
        if (m.GetRowCount(TableIndex.MethodDef) != 145)
            throw new InvalidDataException("Unexpected probe method order");
        Add("GetAddress", "000018", MethodAttributes.Static, "FE06030000062A");
        // The final three methods are only submitted for independent planning.
        // The harness never invents a function pointer or a TypedReference.
        Add("Indirect", "00010818", MethodAttributes.Static, "1D0229010000112A");
        Add("TypedValue", "00010816", MethodAttributes.Static, "02C20300000171030000012A");
        Add("TypedKind", "00010816", MethodAttributes.Static, "02FE1D261D2A");
        m.AddTypeDefinition(type | TypeAttributes.Sealed, Text("Coverage"), Text("Derived"),
            MetadataTokens.TypeDefinitionHandle(2), MetadataTokens.FieldDefinitionHandle(4),
            MetadataTokens.MethodDefinitionHandle(150));
        Add(".ctor", "200001", MethodAttributes.RTSpecialName | MethodAttributes.SpecialName, "0228010000062A");
        Add("Value", "200008", MethodAttributes.Virtual, "1F0C2A");
        // Negative controls. Keep the old standalone pointer consumer and
        // separately try binding a static MethodDef through ldvirtftn.
        Add("DiscardPointer", "00010808", MethodAttributes.Static, "7301000006FE070200000626022A");
        Add("StaticSlot", "00010808", MethodAttributes.Static, "739600000625FE0703000006730300000A6F0400000A2A");
        Add("DiscardBuffer", "00010808", MethodAttributes.Static, "1AE0FE0F26022A");
        Add("ShortBuffer", "00010808", MethodAttributes.Static,
            "1F19E0FE0F1F0D730500000A0A1200280600000A02582A", "07011511390103");
        Add("CopiedBuffer", "00010808", MethodAttributes.Static,
            "1F1AE0FE0F1F0D730500000A0A06261200280600000A02582A", "07011511390103");
        Add("OrderedIndirect", "00010808", MethodAttributes.Static, "0F00FE1371030000012A");
        Add("OrderedReturn", "00010808", MethodAttributes.Static, "02FE132A");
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
            MethodDefinition def = metadata.GetMethodDefinition(handle);
            MethodBodyBlock body = reader.GetMethodBody(def.RelativeVirtualAddress);
            var locals = body.LocalSignature.IsNil ? "" :
                Convert.ToHexString(metadata.GetBlobBytes(metadata.GetStandaloneSignature(body.LocalSignature).Signature));
            string label = metadata.GetString(def.Name);
            if (def.GetDeclaringType() == MetadataTokens.TypeDefinitionHandle(4) && label is ".ctor" or "Value")
                label = "Derived." + label;
            Console.WriteLine($"{label}\t{MetadataTokens.GetToken(handle)}\t" +
                $"{Convert.ToHexString(body.GetILBytes())}\t{locals}\t{body.ExceptionRegions.Length}");
        }
    }
}
