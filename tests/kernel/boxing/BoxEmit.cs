using System;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

internal static class BoxEmit
{
    // These instructions are legal CIL but are not needed by C# for these
    // source shapes. The PE is authored independently, never patched.
    private static void Main()
    {
        var metadata = new MetadataBuilder();
        var il = new BlobBuilder();
        var bodies = new MethodBodyStreamEncoder(il);
        var id = new Guid("419467d7-664b-4996-8255-f852163e3ec3");
        StringHandle Name(string text) => metadata.GetOrAddString(text);
        BlobHandle Blob(string hex) => metadata.GetOrAddBlob(Convert.FromHexString(hex));
        metadata.AddModule(0, Name("Boxes.dll"), metadata.GetOrAddGuid(id), default, default);
        metadata.AddAssembly(Name("Boxes"), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
        var runtime = metadata.AddAssemblyReference(Name("System.Runtime"), new Version(10, 0, 0, 0),
            default, Blob("B03F5F7F11D50A3A"), 0, default);
        TypeReferenceHandle Ref(string type) => metadata.AddTypeReference(runtime, Name("System"), Name(type));
        var obj = Ref("Object");

        var valueType = Ref("ValueType");
        var i4 = Ref("Int32");
        var i8 = Ref("Int64");
        var nullFault = Ref("NullReferenceException");
        var castFault = Ref("InvalidCastException");
        var collect = metadata.AddMemberReference(Ref("GC"), Name("Collect"), Blob("000001"));
        var field = MetadataTokens.FieldDefinitionHandle(1);
        var entry = MetadataTokens.MethodDefinitionHandle(1);
        metadata.AddTypeDefinition(0, default, Name("<Module>"), default, field, entry);
        var holder = metadata.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Sealed |
            TypeAttributes.SequentialLayout, Name("Independent"), Name("Holder"), valueType, field, entry);
        var link = metadata.AddFieldDefinition(FieldAttributes.Public, Name("Link"), Blob("061C"));
        metadata.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed |
            TypeAttributes.BeforeFieldInit, Name("Independent"), Name("Boxes"), obj,
            MetadataTokens.FieldDefinitionHandle(2), entry);
        var result = metadata.AddStandaloneSignature(Blob("070108"));
        // ELEMENT_TYPE_VALUETYPE, TypeDef 2, TypeDefOrRef coded index 8.
        var local = metadata.AddStandaloneSignature(Blob("07011108"));

        MethodDefinitionHandle Add(string method, InstructionEncoder code,
            StandaloneSignatureHandle locals = default, bool helper = false)
        {
            var attributes = (helper ? MethodAttributes.Private : MethodAttributes.Public) |
                MethodAttributes.Static | MethodAttributes.HideBySig;
            return metadata.AddMethodDefinition(attributes, MethodImplAttributes.IL, Name(method),
                Blob(helper ? "0001011008" : "00010808"), bodies.AddMethodBody(code, 4, locals),
                MetadataTokens.ParameterHandle(1));
        }
        static void Typed(InstructionEncoder code, ILOpCode op, EntityHandle type)
        {
            code.OpCode(op);
            code.Token(type);
        }

        var modify = new InstructionEncoder(new BlobBuilder());
        modify.Call(collect);
        modify.LoadArgument(0);
        modify.OpCode(ILOpCode.Dup);
        modify.OpCode(ILOpCode.Ldind_i4);
        modify.LoadConstantI4(37);
        modify.OpCode(ILOpCode.Add);
        modify.OpCode(ILOpCode.Stind_i4);
        modify.OpCode(ILOpCode.Ret);
        var change = Add("Modify", modify, helper: true);

        // Owner has no ordinary object reference across Collect. The only
        // roots are two aliases of the same interior address in two frames.
        // WriteBack instead observes the box again through unbox.any.
        foreach (var method in new[] { "Owner", "WriteBack" })
        {
            var code = new InstructionEncoder(new BlobBuilder());
            code.LoadArgument(0);
            Typed(code, ILOpCode.Box, i4);
            if (method == "WriteBack") code.OpCode(ILOpCode.Dup);
            Typed(code, ILOpCode.Unbox, i4);
            if (method == "Owner") code.OpCode(ILOpCode.Dup);
            code.Call(change);
            if (method == "Owner") code.OpCode(ILOpCode.Ldind_i4);
            else Typed(code, ILOpCode.Unbox_any, i4);
            code.OpCode(ILOpCode.Ret);
            Add(method, code);
        }

        // One interior root retains the containing box AND its reference
        // field. The original default-valued local never holds the child.
        var nested = new InstructionEncoder(new BlobBuilder());
        nested.LoadLocal(0);
        Typed(nested, ILOpCode.Box, holder);
        Typed(nested, ILOpCode.Unbox, holder);
        nested.OpCode(ILOpCode.Dup);
        nested.LoadArgument(0);
        Typed(nested, ILOpCode.Box, i4);
        Typed(nested, ILOpCode.Stfld, link);
        nested.Call(collect);
        Typed(nested, ILOpCode.Ldfld, link);
        Typed(nested, ILOpCode.Unbox_any, i4);
        nested.OpCode(ILOpCode.Ret);
        Add("Nested", nested, local);

        // unbox.any takes a copy, whereas unbox aliases the same payload.
        var copy = new InstructionEncoder(new BlobBuilder());
        copy.LoadArgument(0);
        Typed(copy, ILOpCode.Box, i4);
        copy.OpCode(ILOpCode.Dup);
        Typed(copy, ILOpCode.Unbox_any, i4);
        copy.StoreLocal(0);
        copy.OpCode(ILOpCode.Dup);
        Typed(copy, ILOpCode.Unbox, i4);
        copy.Call(change);
        copy.LoadLocal(0);
        copy.LoadConstantI4(11);
        copy.OpCode(ILOpCode.Add);
        copy.StoreLocal(0);
        Typed(copy, ILOpCode.Unbox_any, i4);
        copy.LoadLocal(0);
        copy.OpCode(ILOpCode.Sub);
        copy.OpCode(ILOpCode.Ret);
        Add("Copy", copy, result);

        foreach (var method in new[] { "Null", "Wrong" })
        {
            var flow = new ControlFlowBuilder();
            var code = new InstructionEncoder(new BlobBuilder(), flow);
            var body = code.DefineLabel();
            var handler = code.DefineLabel();
            var done = code.DefineLabel();
            code.MarkLabel(body);
            if (method == "Null") code.OpCode(ILOpCode.Ldnull);
            else
            {
                code.LoadArgument(0);
                code.OpCode(ILOpCode.Conv_i8);
                Typed(code, ILOpCode.Box, i8);
            }
            Typed(code, ILOpCode.Unbox, i4);
            code.OpCode(ILOpCode.Ldind_i4);
            code.StoreLocal(0);
            code.Branch(ILOpCode.Leave_s, done);
            code.MarkLabel(handler);
            code.OpCode(ILOpCode.Pop);
            code.LoadConstantI4(method == "Null" ? -701 : -702);
            code.StoreLocal(0);
            code.Branch(ILOpCode.Leave_s, done);
            code.MarkLabel(done);
            code.LoadLocal(0);
            code.OpCode(ILOpCode.Ret);
            flow.AddCatchRegion(body, handler, handler, done, method == "Null" ? nullFault : castFault);
            Add(method, code, result);
        }
        var sweep = new InstructionEncoder(new BlobBuilder());
        sweep.Call(collect);
        sweep.LoadArgument(0);
        sweep.OpCode(ILOpCode.Ret);
        Add("Sweep", sweep);

        // A separate invalid instruction. Never run this method on the
        // reference VM or include it in the valid-operation totals.
        var invalid = new InstructionEncoder(new BlobBuilder());
        invalid.LoadArgument(0);
        Typed(invalid, ILOpCode.Box, i4);
        Typed(invalid, ILOpCode.Unbox, obj);
        invalid.OpCode(ILOpCode.Pop);
        invalid.LoadArgument(0);
        invalid.OpCode(ILOpCode.Ret);
        Add("Invalid", invalid);

        var image = new ManagedPEBuilder(
            new PEHeaderBuilder(imageCharacteristics: Characteristics.ExecutableImage | Characteristics.Dll),
            new MetadataRootBuilder(metadata), il, flags: CorFlags.ILOnly,
            deterministicIdProvider: _ => new BlobContentId(id, 0x62b13d17));
        var bytes = new BlobBuilder();
        image.Serialize(bytes);
        File.WriteAllBytes("Boxes.dll", bytes.ToArray());
    }
}
