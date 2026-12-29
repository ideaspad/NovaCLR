using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

static class Rejected
{
    // Only the C host loads this image. Every rejected method starts with
    // 1 / 0 so accidental execution before verification is observable.
    public static void Write()
    {
        var metadata = new MetadataBuilder();
        var bodies = new BlobBuilder();
        var stream = new MethodBodyStreamEncoder(bodies);
        var id = new Guid("78f2753a-7248-4b1a-95f8-9af6ec7c4fbf");
        StringHandle Name(string text) => metadata.GetOrAddString(text);
        BlobHandle Blob(string hex) => metadata.GetOrAddBlob(Convert.FromHexString(hex));
        metadata.AddModule(0, Name("Rejected.dll"), metadata.GetOrAddGuid(id), default, default);
        metadata.AddAssembly(Name("Rejected"), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
        var runtime = Assembly.GetExecutingAssembly().GetReferencedAssemblies().Single(a => a.Name == "System.Runtime");
        var reference = metadata.AddAssemblyReference(Name(runtime.Name!), runtime.Version!, default,
            metadata.GetOrAddBlob(runtime.GetPublicKeyToken()!), 0, default);
        var root = metadata.AddTypeReference(reference, Name("System"), Name("Object"));
        void Type(string name, TypeAttributes flags, EntityHandle parent) =>
            metadata.AddTypeDefinition(flags, default, Name(name), parent,
                MetadataTokens.FieldDefinitionHandle(1), MetadataTokens.MethodDefinitionHandle(1));
        Type("<Module>", 0, default);
        Type("BadLocals", TypeAttributes.Abstract | TypeAttributes.Sealed | TypeAttributes.Public, root);
        var unary = Blob("00010808");
        var binary = Blob("0002080808");
        var pointer = metadata.AddStandaloneSignature(Blob("07011B00010808"));
        metadata.AddStandaloneSignature(unary);
        metadata.AddStandaloneSignature(binary);
        var cdecl = metadata.AddStandaloneSignature(Blob("07011B01010808"));
        void Method(string name, BlobHandle signature, string il, StandaloneSignatureHandle locals = default)
        {
            var bytes = new BlobBuilder();
            bytes.WriteBytes(Convert.FromHexString(il.Replace(" ", "")));
            int offset = stream.AddMethodBody(new InstructionEncoder(bytes), 4, locals,
                MethodBodyAttributes.InitLocals);
            metadata.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static,
                MethodImplAttributes.IL, Name(name), signature, offset, MetadataTokens.ParameterHandle(1));
        }
        const string Guard = "17 16 5B 26 ";
        const string Read = "02 06 29 02000011 2A";
        Method("Increment", unary, "02 17 58 2A");
        Method("Add", binary, "02 03 58 2A");
        Method("WrongTarget", unary, Guard + "FE06 02000006 0A " + Read, pointer);
        Method("ZeroInit", unary, Guard + Read, pointer);
        Method("MaybeAssigned", unary, Guard + "02 2C07 FE06 01000006 0A " + Read, pointer);
        Method("WrongCall", unary, Guard + "FE06 01000006 0A 02 02 06 29 03000011 2A", pointer);
        Method("WrongSource", unary, Guard + "02 0A 02 2A", pointer);
        Method("Unmanaged", unary, Guard + "02 2A", cdecl);
        var pe = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(metadata),
            bodies, deterministicIdProvider: _ => new BlobContentId(id, 0));
        var output = new BlobBuilder();
        pe.Serialize(output);
        File.WriteAllBytes("Rejected.dll", output.ToArray());
    }
}
