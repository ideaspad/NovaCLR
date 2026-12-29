using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Security.Cryptography;
using System.Text;

static class Emitter
{
    const string Runtime = "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a";

    public static void Emit(string batch, Literal[] fields, ILOpCode instruction)
    {
        var md = new MetadataBuilder();
        var code = new BlobBuilder();
        var bodies = new MethodBodyStreamEncoder(code);
        StringHandle S(string name) => md.GetOrAddString(name);
        BlobHandle Sig(params byte[] bytes) => md.GetOrAddBlob(bytes);
        var guid = new Guid(SHA256.HashData(Encoding.ASCII.GetBytes(batch)).AsSpan(0, 16));
        md.AddModule(0, S(batch + ".dll"), md.GetOrAddGuid(guid), default, default);
        md.AddAssembly(S(batch), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.Sha256);
        var types = new Dictionary<(string, string), TypeReferenceHandle>();
        var libraries = new Dictionary<string, AssemblyReferenceHandle>();
        TypeReferenceHandle Ref(string name, string library = Runtime)
        {
            if (types.TryGetValue((name, library), out var type)) return type;
            if (!libraries.TryGetValue(library, out var assembly))
            {
                var id = new AssemblyName(library);
                libraries[library] = assembly = md.AddAssemblyReference(S(id.Name!), id.Version!, default,
                    Sig(id.GetPublicKeyToken()!), 0, default);
            }
            int nested = name.LastIndexOf('+');
            int dot = name.LastIndexOf('.');
            return types[(name, library)] = nested >= 0
                ? md.AddTypeReference(Ref(name[..nested], library), default, S(name[(nested + 1)..]))
                : md.AddTypeReference(assembly, S(name[..dot]), S(name[(dot + 1)..]));
        }
        var first = MetadataTokens.MethodDefinitionHandle(1);
        var field = MetadataTokens.FieldDefinitionHandle(1);
        md.AddTypeDefinition(0, default, S("<Module>"), default, field, first);
        var obj = Ref("System.Object");
        md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
            default, S(batch), obj, field, first);
        // Resolve the field in a separate method. The runtime may report a
        // missing field while compiling the callee, before its first instruction.
        void CatchMissing(string name, MethodDefinitionHandle load)
        {
            var flow = new ControlFlowBuilder();
            var il = new InstructionEncoder(new BlobBuilder(), flow);
            var start = il.DefineLabel();
            var handler = il.DefineLabel();
            var done = il.DefineLabel();
            il.MarkLabel(start);
            il.LoadArgument(0);
            il.Call(load);
            il.OpCode(ILOpCode.Pop);
            il.LoadConstantI4(0);
            il.StoreLocal(0);
            il.Branch(ILOpCode.Leave_s, done);
            il.MarkLabel(handler);
            il.OpCode(ILOpCode.Pop);
            il.LoadConstantI4(1);
            il.StoreLocal(0);
            il.Branch(ILOpCode.Leave_s, done);
            il.MarkLabel(done);
            il.LoadLocal(0);
            il.LoadArgument(0);
            il.OpCode(ILOpCode.Xor);
            il.OpCode(ILOpCode.Ret);
            flow.AddCatchRegion(start, handler, handler, done, Ref("System.MissingFieldException"));
            var locals = md.AddStandaloneSignature(Sig(7, 1, 8));
            md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
                S(name), Sig(0, 1, 8, 8), bodies.AddMethodBody(il, 2, locals), MetadataTokens.ParameterHandle(1));
        }

        Ref("System.MissingFieldException");
        var empty = md.AddMemberReference(Ref("System.String"), S("Empty"), Sig(6, 14));
        for (int i = 0; i < fields.Length; ++i)
        {
            var item = fields[i];
            var signature = new BlobBuilder();
            signature.WriteByte(6); // FIELD
            if (item.Enum)
            {
                // An enum literal can be declared on a different type.
                signature.WriteByte(0x11);
                signature.WriteCompressedInteger(CodedIndex.TypeDefOrRef(Ref(item.EnumType, item.Library)));
            }
            else
            {
                var tag = item.Primitive == "NullReference" ? (byte)14 :
                    (byte)Enum.Parse<ConstantTypeCode>(item.Primitive);
                signature.WriteByte(tag);
            }
            var member = md.AddMemberReference(Ref(item.Owner, item.Library), S(item.Name), md.GetOrAddBlob(signature));
            var il = new InstructionEncoder(new BlobBuilder());
            il.OpCode(instruction);
            il.Token(member);
            il.OpCode(ILOpCode.Pop);
            il.LoadArgument(0);
            il.OpCode(ILOpCode.Ret);
            var read = md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
                S($"Read{i:D3}"), Sig(0, 1, 8, 8), bodies.AddMethodBody(il, 2), MetadataTokens.ParameterHandle(1));
            CatchMissing($"F{i:D3}", read);
        }
        {
            // Unlike a literal, String.Empty has actual static storage.
            var il = new InstructionEncoder(new BlobBuilder());
            il.OpCode(ILOpCode.Ldsfld);
            il.Token(empty);
            il.OpCode(ILOpCode.Ldnull);
            il.OpCode(ILOpCode.Ceq);
            il.LoadArgument(0);
            il.OpCode(ILOpCode.Xor);
            il.OpCode(ILOpCode.Ret);
            md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
                S("Control"), Sig(0, 1, 8, 8), bodies.AddMethodBody(il, 2), MetadataTokens.ParameterHandle(1));
        }
        var pe = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(md), code,
            deterministicIdProvider: blobs => {
                using var hash = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
                foreach (var blob in blobs) hash.AppendData(blob.GetBytes());
                return BlobContentId.FromHash(hash.GetHashAndReset());
            });
        var image = new BlobBuilder();
        pe.Serialize(image);
        var bytes = image.ToArray();
        File.WriteAllBytes(batch + ".dll", bytes);
        var probe = Assembly.Load(bytes).GetType(batch, true)!;
        using var oracle = new StreamWriter(batch + ".oracle.tsv");
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        for (int i = 0; i < fields.Length; ++i)
        {
            var read = probe.GetMethod($"Read{i:D3}")!;
            var il = read.GetMethodBody()!.GetILAsByteArray()!;
            var caller = probe.GetMethod($"F{i:D3}")!;
            var region = caller.GetMethodBody()!.ExceptionHandlingClauses.Single();
            if (region.Flags != ExceptionHandlingClauseOptions.Clause ||
                region.CatchType != typeof(MissingFieldException) ||
                region.TryOffset != 0 || region.TryLength != 11 ||
                region.HandlerOffset != 11 || region.HandlerLength != 5)
                throw new InvalidDataException(fields[i].Key);
            string Direct(int input)
            {
                try { read.Invoke(null, [input]); }
                catch (TargetInvocationException ex) when (ex.InnerException?.GetType() == typeof(MissingFieldException))
                {
                    return ex.InnerException!.GetType().FullName!;
                }
                throw new InvalidDataException("Unexpected field access: " + fields[i].Key);
            }
            var exceptions = inputs.Select(Direct).ToArray();
            var values = inputs.Select(x => (int)caller.Invoke(null, [x])!).ToArray();
            if (!values.SequenceEqual(inputs.Select(x => x ^ 1))) throw new InvalidDataException(fields[i].Key);
            oracle.WriteLine($"{read.Name}\t{read.MetadataToken:X8}\t{Convert.ToHexString(il)}\t" +
                $"{string.Join(',', exceptions)}\t{string.Join(',', values)}");
        }
        var control = probe.GetMethod("Control")!;
        if (!inputs.Select(x => (int)control.Invoke(null, [x])!).SequenceEqual(inputs))
            throw new InvalidDataException("String.Empty control failed");
    }
}
