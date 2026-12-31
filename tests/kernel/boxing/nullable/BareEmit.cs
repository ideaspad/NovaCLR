using System;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

internal static class BareEmit
{
    // These instructions are legal CIL but are not needed by C# for these
    // source shapes. The PE is authored independently, never patched.
    private static void Main()
    {
        var metadata = new MetadataBuilder();
        var il = new BlobBuilder();
        var bodies = new MethodBodyStreamEncoder(il);
        var id = new Guid("b0aff2e1-e989-4839-b1e1-feac66261d2a");
        StringHandle Name(string text) => metadata.GetOrAddString(text);
        BlobHandle Blob(string hex) => metadata.GetOrAddBlob(Convert.FromHexString(hex));
        metadata.AddModule(0, Name("Bare.dll"), metadata.GetOrAddGuid(id), default, default);
        metadata.AddAssembly(Name("Bare"), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
        var runtime = metadata.AddAssemblyReference(Name("System.Runtime"), new Version(10, 0, 0, 0),
            default, Blob("B03F5F7F11D50A3A"), 0, default);
        TypeReferenceHandle Ref(string type) => metadata.AddTypeReference(runtime, Name("System"), Name(type));
        var obj = Ref("Object");

        Ref("Nullable`1");
        // GENERICINST VALUETYPE TypeRef(2) [I4]
        var maybe = metadata.AddTypeSpecification(Blob("1511090108"));
        var i4 = Ref("Int32");
        var i8 = Ref("Int64");
        var nullFault = Ref("NullReferenceException");
        var castFault = Ref("InvalidCastException");
        var collect = metadata.AddMemberReference(Ref("GC"), Name("Collect"), Blob("000001"));
        var field = MetadataTokens.FieldDefinitionHandle(1);
        var entry = MetadataTokens.MethodDefinitionHandle(1);
        metadata.AddTypeDefinition(0, default, Name("<Module>"), default, field, entry);
        metadata.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed |
            TypeAttributes.BeforeFieldInit, Name("Independent"), Name("Bare"), obj, field, entry);
        var result = metadata.AddStandaloneSignature(Blob("070108"));

        static void Typed(InstructionEncoder code, ILOpCode op, EntityHandle type)
        {
            code.OpCode(op);
            code.Token(type);
        }
        foreach (var method in new[] { "Read", "Empty", "Detach", "Wrong" })
        {
            var flow = new ControlFlowBuilder();
            var code = new InstructionEncoder(new BlobBuilder(), flow);
            var body = code.DefineLabel();
            var first = code.DefineLabel();
            var second = code.DefineLabel();
            var done = code.DefineLabel();
            code.MarkLabel(body);
            if (method == "Empty") code.OpCode(ILOpCode.Ldnull);
            else
            {
                code.LoadArgument(0);
                if (method == "Wrong") code.OpCode(ILOpCode.Conv_i8);
                Typed(code, ILOpCode.Box, method == "Wrong" ? i8 : i4);
            }
            if (method == "Detach") code.OpCode(ILOpCode.Dup);
            Typed(code, ILOpCode.Unbox, maybe);
            code.Call(collect);
            if (method == "Detach")
            {
                Typed(code, ILOpCode.Initobj, maybe);
                Typed(code, ILOpCode.Unbox_any, i4);
            }
            else
            {
                Typed(code, ILOpCode.Ldobj, maybe);
                Typed(code, ILOpCode.Box, maybe);
                if (method == "Empty")
                {
                    code.OpCode(ILOpCode.Ldnull);
                    code.OpCode(ILOpCode.Ceq);
                }
                else Typed(code, ILOpCode.Unbox_any, i4);
            }
            code.StoreLocal(0);
            code.Branch(ILOpCode.Leave_s, done);
            void Handler(LabelHandle label, int answer)
            {
                code.MarkLabel(label);
                code.OpCode(ILOpCode.Pop);
                code.LoadConstantI4(answer);
                code.StoreLocal(0);
                code.Branch(ILOpCode.Leave_s, done);
            }
            Handler(first, -701);
            Handler(second, -702);
            code.MarkLabel(done);
            code.LoadLocal(0);
            code.OpCode(ILOpCode.Ret);
            flow.AddCatchRegion(body, first, first, second, nullFault);
            flow.AddCatchRegion(body, first, second, done, castFault);
            metadata.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static |
                MethodAttributes.HideBySig, MethodImplAttributes.IL, Name(method),
                Blob("00010808"), bodies.AddMethodBody(code, 3, result), MetadataTokens.ParameterHandle(1));
        }
        var sweep = new InstructionEncoder(new BlobBuilder());
        sweep.Call(collect);
        sweep.LoadArgument(0);
        sweep.OpCode(ILOpCode.Ret);
        metadata.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static |
            MethodAttributes.HideBySig, MethodImplAttributes.IL, Name("Sweep"),
            Blob("00010808"), bodies.AddMethodBody(sweep, 1), MetadataTokens.ParameterHandle(1));
        var image = new ManagedPEBuilder(
            new PEHeaderBuilder(imageCharacteristics: Characteristics.ExecutableImage | Characteristics.Dll),
            new MetadataRootBuilder(metadata), il, flags: CorFlags.ILOnly,
            deterministicIdProvider: _ => new BlobContentId(id, 0x4c134162));
        var bytes = new BlobBuilder();
        image.Serialize(bytes);
        File.WriteAllBytes("Bare.dll", bytes.ToArray());
    }
}
