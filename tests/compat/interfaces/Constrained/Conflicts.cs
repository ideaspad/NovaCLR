using System.Buffers.Binary;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

static class Conflicts
{
    public static string Run()
    {
        var md = new MetadataBuilder();
        var bodies = new BlobBuilder();
        var encoder = new MethodBodyStreamEncoder(bodies);
        StringHandle Name(string name) => md.GetOrAddString(name);
        var id = new Guid("76204458-7ab7-4424-b45e-717853696632");
        md.AddModule(0, Name("Conflicts.dll"), md.GetOrAddGuid(id), default, default);
        md.AddAssembly(Name("Conflicts"), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
        var runtime = Assembly.GetExecutingAssembly().GetReferencedAssemblies().Single(a => a.Name == "System.Runtime");
        var scope = md.AddAssemblyReference(Name(runtime.Name!), runtime.Version!, default,
            md.GetOrAddBlob(runtime.GetPublicKeyToken()!), 0, default);
        TypeReferenceHandle SystemType(string name, string ns = "System") =>
            md.AddTypeReference(scope, Name(ns), Name(name));
        var valueType = SystemType("ValueType");
        var obj = SystemType("Object");
        var ambiguous = SystemType("AmbiguousImplementationException", "System.Runtime");
        var missing = SystemType("EntryPointNotFoundException");
        var instance = md.GetOrAddBlob(new byte[] {0x20, 1, 8, 8});
        var scalar = md.GetOrAddBlob(new byte[] {0, 1, 8, 8});
        var parameter = MetadataTokens.ParameterHandle(1);
        TypeDefinitionHandle Define(string name, TypeAttributes flags, EntityHandle parent) =>
            md.AddTypeDefinition(flags, default, Name(name), parent, MetadataTokens.FieldDefinitionHandle(1),
                MetadataTokens.MethodDefinitionHandle(md.GetRowCount(TableIndex.MethodDef) + 1));

        Define("<Module>", 0, default);
        const TypeAttributes contract = TypeAttributes.Public | TypeAttributes.Interface | TypeAttributes.Abstract;
        var root = Define("IRoot", contract, default);
        int Body(int delta)
        {
            var il = new InstructionEncoder(new BlobBuilder());
            il.LoadArgument(1);
            il.LoadConstantI4(delta);
            il.OpCode(ILOpCode.Add);
            il.OpCode(ILOpCode.Ret);
            return encoder.AddMethodBody(il, 2);
        }
        const MethodAttributes virtualSlot = MethodAttributes.Virtual | MethodAttributes.HideBySig;
        var read = md.AddMethodDefinition(virtualSlot | MethodAttributes.Public | MethodAttributes.NewSlot,
            MethodImplAttributes.IL, Name("Read"), instance, Body(17), parameter);
        TypeDefinitionHandle Override(string name, TypeDefinitionHandle parent, int? delta)
        {
            var type = Define(name, contract, default);
            md.AddInterfaceImplementation(type, parent);
            if (parent != root)
                md.AddInterfaceImplementation(type, root);
            var flags = virtualSlot | MethodAttributes.Private | MethodAttributes.Final;
            if (!delta.HasValue)
                flags |= MethodAttributes.Abstract;
            var body = md.AddMethodDefinition(flags, MethodImplAttributes.IL, Name("IRoot.Read"),
                instance, delta.HasValue ? Body(delta.Value) : -1, parameter);
            md.AddMethodImplementation(type, body, read);
            return type;
        }
        var left = Override("ILeft", root, 19);
        var right = Override("IRight", root, 23);
        var again = Override("IAgain", left, null);
        TypeDefinitionHandle Receiver(string name, params TypeDefinitionHandle[] faces)
        {
            var type = Define(name, TypeAttributes.Public | TypeAttributes.SequentialLayout |
                TypeAttributes.Sealed, valueType);
            foreach (var face in faces)
                md.AddInterfaceImplementation(type, face);
            return type;
        }
        var diamond = Receiver("Diamond", left, right, root);
        var reabstracted = Receiver("NoBody", again, left, root);
        var valid = Receiver("Valid", left, root);
        Define("ConflictCases", TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed, obj);

        var entries = new Dictionary<string, TypeDefinitionHandle>();
        void Entry(string name, TypeDefinitionHandle type, TypeReferenceHandle exception = default)
        {
            entries.Add(name, type);
            var locals = new BlobBuilder();
            var slots = new BlobEncoder(locals).LocalVariableSignature(2);
            slots.AddVariable().Type().Type(type, true);
            slots.AddVariable().Type().Int32();
            var signature = md.AddStandaloneSignature(md.GetOrAddBlob(locals));
            var flow = new ControlFlowBuilder();
            var il = new InstructionEncoder(new BlobBuilder(), flow);
            var run = il.DefineLabel();
            il.LoadArgument(0);
            il.Branch(ILOpCode.Brtrue_s, run);
            il.LoadConstantI4(37);
            il.OpCode(ILOpCode.Ret);
            il.MarkLabel(run);
            il.OpCode(ILOpCode.Nop); // enter the protected region by fallthrough
            var start = il.DefineLabel();
            il.MarkLabel(start);
            il.LoadLocalAddress(0);
            il.OpCode(ILOpCode.Initobj);
            il.Token(type);
            il.LoadLocalAddress(0);
            il.LoadArgument(0);
            il.OpCode(ILOpCode.Constrained);
            il.Token(type);
            il.OpCode(ILOpCode.Callvirt);
            il.Token(read);
            if (!exception.IsNil)
            {
                var handler = il.DefineLabel();
                var end = il.DefineLabel();
                il.StoreLocal(1);
                il.Branch(ILOpCode.Leave_s, end);
                il.MarkLabel(handler);
                il.OpCode(ILOpCode.Pop);
                il.LoadArgument(0);
                il.LoadConstantI4(exception == ambiguous ? 101 : 203);
                il.OpCode(ILOpCode.Add);
                il.StoreLocal(1);
                il.Branch(ILOpCode.Leave_s, end);
                il.MarkLabel(end);
                il.LoadLocal(1);
                flow.AddCatchRegion(start, handler, handler, end, exception);
            }
            il.OpCode(ILOpCode.Ret);
            md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
                Name(name), scalar, encoder.AddMethodBody(il, 2, signature, MethodBodyAttributes.InitLocals), parameter);
        }
        Entry("Ambiguous", diamond);
        Entry("Reabstracted", reabstracted);
        Entry("CatchAmbiguous", diamond, ambiguous);
        Entry("CatchReabstracted", reabstracted, missing);
        Entry("Working", valid);

        var builder = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(md),
            bodies, deterministicIdProvider: _ => new BlobContentId(id, 0));
        var output = new BlobBuilder();
        builder.Serialize(output);
        var bytes = output.ToArray();
        File.WriteAllBytes("Conflicts.dll", bytes);
        var cases = Assembly.Load(bytes).GetType("ConflictCases", true)!;
        using var writer = new StreamWriter("conflicts.txt");
        int faults = 0, returned = 0;
        foreach (var input in new[] {0, 42, -3})
        {
            foreach (var (name, receiver) in entries)
            {
                var method = cases.GetMethod(name)!;
                var il = method.GetMethodBody()!.GetILAsByteArray()!;
                if (il.Length < 29 || il[0x12] != 0xfe || il[0x13] != 0x16 || il[0x18] != 0x6f ||
                    BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(0x14)) != MetadataTokens.GetToken(receiver) ||
                    BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(0x19)) != MetadataTokens.GetToken(read))
                    throw new InvalidDataException($"Invalid constrained call in {name}");
                var invoke = method.CreateDelegate<Func<int, int>>();
                try
                {
                    int result = invoke(input);
                    int expected = input == 0 ? 37 : name switch
                    {
                        "Working" => input + 19,
                        "CatchAmbiguous" => input + 101,
                        "CatchReabstracted" => input + 203,
                        _ => throw new InvalidDataException($"Missing exception in {name}")
                    };
                    if (result != expected)
                        throw new InvalidDataException($"{name}({input}) returned {result} instead of {expected}");
                    writer.WriteLine($"{name} {input} {result} ok");
                    ++returned;
                }
                catch (Exception error) when (input != 0 &&
                    ((name == "Ambiguous" && error.GetType() == typeof(System.Runtime.AmbiguousImplementationException)) ||
                     (name == "Reabstracted" && error.GetType() == typeof(EntryPointNotFoundException))))
                {
                    writer.WriteLine($"{name} {input} 0 {error.GetType().FullName}");
                    ++faults;
                }
            }
        }
        if (faults != 4 || returned != 11)
            throw new InvalidDataException("Incomplete constrained conflict coverage");
        return $"returns={returned} faults={faults}";
    }
}
