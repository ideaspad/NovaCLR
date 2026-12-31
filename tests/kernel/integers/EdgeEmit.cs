using System;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

internal static class EdgeEmit
{
    // These instructions are legal CIL but are not needed by C# for these
    // source shapes. The PE is authored independently, never patched.
    private static void Main()
    {
        var metadata = new MetadataBuilder();
        var il = new BlobBuilder();
        var bodies = new MethodBodyStreamEncoder(il);
        var id = new Guid("34da179c-8429-407f-bd44-a819670df0fe");
        StringHandle Name(string text) => metadata.GetOrAddString(text);
        BlobHandle Blob(string hex) => metadata.GetOrAddBlob(Convert.FromHexString(hex));
        metadata.AddModule(0, Name("Edges.dll"), metadata.GetOrAddGuid(id), default, default);
        metadata.AddAssembly(Name("Edges"), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
        var runtime = metadata.AddAssemblyReference(Name("System.Runtime"), new Version(10, 0, 0, 0),
            default, Blob("B03F5F7F11D50A3A"), 0, default);
        TypeReferenceHandle Ref(string type) => metadata.AddTypeReference(runtime, Name("System"), Name(type));
        var obj = Ref("Object");
        var overflow = Ref("OverflowException");
        var arithmetic = Ref("ArithmeticException");
        var firstField = MetadataTokens.FieldDefinitionHandle(1);
        var firstMethod = MetadataTokens.MethodDefinitionHandle(1);
        metadata.AddTypeDefinition(0, default, Name("<Module>"), default, firstField, firstMethod);
        metadata.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed |
            TypeAttributes.BeforeFieldInit, Name("Independent"), Name("Edges"), obj, firstField, firstMethod);
        var locals = metadata.AddStandaloneSignature(Blob("070108"));

        void Add(string method, InstructionEncoder code)
        {
            int offset = bodies.AddMethodBody(code, 2, locals);
            metadata.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static |
                MethodAttributes.HideBySig, MethodImplAttributes.IL, Name(method), Blob("00010808"),
                offset, MetadataTokens.ParameterHandle(1));
        }

        var widen = new InstructionEncoder(new BlobBuilder());
        widen.LoadArgument(0);
        widen.OpCode(ILOpCode.Conv_ovf_u8_un);
        widen.OpCode(ILOpCode.Conv_r_un);
        widen.LoadConstantR8(4);
        widen.OpCode(ILOpCode.Div);
        widen.OpCode(ILOpCode.Conv_i4);
        widen.OpCode(ILOpCode.Ret);
        Add("UnsignedWiden", widen);

        foreach (var variant in new[] { "Single", "Double", "Nan" })
        {
            var flow = new ControlFlowBuilder();
            var code = new InstructionEncoder(new BlobBuilder(), flow);
            var body = code.DefineLabel();
            var first = code.DefineLabel();
            var second = code.DefineLabel();
            var done = code.DefineLabel();
            code.MarkLabel(body);
            if (variant == "Single") code.LoadConstantR4(-1);
            else code.LoadConstantR8(variant == "Nan" ? 0 : 1);
            code.LoadArgument(0);
            code.OpCode(variant == "Single" ? ILOpCode.Conv_r4 : ILOpCode.Conv_r8);
            code.OpCode(ILOpCode.Div);
            code.OpCode(ILOpCode.Ckfinite);
            code.OpCode(ILOpCode.Conv_i4);
            code.StoreLocal(0);
            code.Branch(ILOpCode.Leave_s, done);
            void Handler(LabelHandle label, int result)
            {
                code.MarkLabel(label);
                code.OpCode(ILOpCode.Pop);
                code.LoadConstantI4(result);
                code.StoreLocal(0);
                code.Branch(ILOpCode.Leave_s, done);
            }
            Handler(first, -900002);
            Handler(second, -900003);
            code.MarkLabel(done);
            code.LoadLocal(0);
            code.OpCode(ILOpCode.Ret);
            flow.AddCatchRegion(body, first, first, second, overflow);
            flow.AddCatchRegion(body, first, second, done, arithmetic);
            Add("Finite" + variant, code);
        }
        var image = new ManagedPEBuilder(
            new PEHeaderBuilder(imageCharacteristics: Characteristics.ExecutableImage | Characteristics.Dll),
            new MetadataRootBuilder(metadata), il, flags: CorFlags.ILOnly,
            deterministicIdProvider: _ => new BlobContentId(id, 0x41e56728));
        var bytes = new BlobBuilder();
        image.Serialize(bytes);
        File.WriteAllBytes("Edges.dll", bytes.ToArray());
    }
}
