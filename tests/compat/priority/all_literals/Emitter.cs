using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Security.Cryptography;
using System.Text;

static class Emitter
{
    const string Runtime = "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a";

    public static void Emit(string batch, Literal[] fields)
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
        byte Index(TypeReferenceHandle type) => checked((byte)CodedIndex.TypeDefOrRef(type));
        var first = MetadataTokens.MethodDefinitionHandle(1);
        var field = MetadataTokens.FieldDefinitionHandle(1);
        md.AddTypeDefinition(0, default, S("<Module>"), default, field, first);
        var obj = Ref("System.Object");
        md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
            default, S(batch), obj, field, first);
        var type = Ref("System.Type");
        var info = Ref("System.Reflection.FieldInfo");
        var fromHandle = md.AddMemberReference(type, S("GetTypeFromHandle"),
            Sig(0, 1, 0x12, Index(type), 0x11, Index(Ref("System.RuntimeTypeHandle"))));
        var getField = md.AddMemberReference(type, S("GetField"), Sig(0x20, 1, 0x12, Index(info), 0x0e));
        var attributes = md.AddMemberReference(info, S("get_Attributes"),
            Sig(0x20, 0, 0x11, Index(Ref("System.Reflection.FieldAttributes"))));
        var literal = md.AddMemberReference(info, S("get_IsLiteral"), Sig(0x20, 0, 2));
        var isStatic = md.AddMemberReference(info, S("get_IsStatic"), Sig(0x20, 0, 2));
        var initOnly = md.AddMemberReference(info, S("get_IsInitOnly"), Sig(0x20, 0, 2));
        var raw = md.AddMemberReference(info, S("GetRawConstantValue"), Sig(0x20, 0, 0x1c));
        var value = md.AddMemberReference(info, S("GetValue"), Sig(0x20, 1, 0x1c, 0x1c));
        var getType = md.AddMemberReference(obj, S("GetType"), Sig(0x20, 0, 0x12, Index(type)));
        var equal = md.AddMemberReference(type, S("op_Equality"), Sig(0, 2, 2, 0x12, Index(type), 0x12, Index(type)));
        var same = md.AddMemberReference(Ref("System.String"), S("op_Equality"), Sig(0, 2, 2, 0x0e, 0x0e));
        var single = md.AddMemberReference(Ref("System.BitConverter"), S("SingleToInt32Bits"), Sig(0, 1, 8, 12));
        var real = md.AddMemberReference(Ref("System.BitConverter"), S("DoubleToInt64Bits"), Sig(0, 1, 10, 13));
        for (int i = 0; i < fields.Length; i++)
        {
            var item = fields[i];
            var owner = Ref(item.Owner, item.Library);
            var primitive = Ref("System." + (item.Primitive == "NullReference" ? "String" : item.Primitive));
            var il = new InstructionEncoder(new BlobBuilder());
            void Read(MemberReferenceHandle member)
            {
                il.OpCode(ILOpCode.Ldtoken); il.Token(owner);
                il.Call(fromHandle);
                il.LoadString(md.GetOrAddUserString(item.Name));
                il.OpCode(ILOpCode.Callvirt); il.Token(getField);
                if (member == value) il.OpCode(ILOpCode.Ldnull);
                il.OpCode(ILOpCode.Callvirt); il.Token(member);
            }
            void Accumulate(int bit)
            {
                if (bit == 0) return;
                il.LoadConstantI4(bit);
                il.OpCode(ILOpCode.Shl);
                il.OpCode(ILOpCode.Or);
            }
            void Flag(MemberReferenceHandle member, int expected, int bit)
            {
                Read(member);
                il.LoadConstantI4(expected);
                il.OpCode(ILOpCode.Ceq);
                Accumulate(bit);
            }
            Flag(attributes, item.Attributes, 0);
            Flag(literal, (item.Attributes >> 6) & 1, 1);
            Flag(isStatic, (item.Attributes >> 4) & 1, 2);
            Flag(initOnly, (item.Attributes >> 5) & 1, 3);
            foreach (var member in new[] { raw, value })
            {
                int bit = member == raw ? 4 : 6;
                Read(member);
                var b = item.Bytes;
                if (item.Primitive == "String")
                {
                    il.OpCode(ILOpCode.Castclass); il.Token(primitive);
                    il.LoadString(md.GetOrAddUserString(Encoding.Unicode.GetString(b)));
                    il.Call(same);
                }
                else if (item.Primitive == "NullReference")
                {
                    il.OpCode(ILOpCode.Ldnull);
                    il.OpCode(ILOpCode.Ceq);
                }
                else
                {
                    il.OpCode(ILOpCode.Unbox_any); il.Token(primitive);
                    if (item.Primitive == "Single") il.Call(single);
                    if (item.Primitive == "Double") il.Call(real);
                    if (b.Length == 8) il.LoadConstantI8(BitConverter.ToInt64(b));
                    else il.LoadConstantI4(item.Primitive switch
                    {
                        "SByte" => unchecked((sbyte)b[0]),
                        "Int16" => BitConverter.ToInt16(b),
                        _ when b.Length == 1 => b[0],
                        _ when b.Length == 2 => BitConverter.ToUInt16(b),
                        _ => BitConverter.ToInt32(b)
                    });
                    il.OpCode(ILOpCode.Ceq);
                }
                Accumulate(bit);
                Read(member);
                if (item.Primitive == "NullReference")
                {
                    il.OpCode(ILOpCode.Ldnull);
                    il.OpCode(ILOpCode.Ceq);
                }
                else
                {
                    il.OpCode(ILOpCode.Callvirt); il.Token(getType);
                    il.OpCode(ILOpCode.Ldtoken);
                    il.Token(member == value && item.Enum ? Ref(item.EnumType, item.Library) : primitive);
                    il.Call(fromHandle);
                    il.Call(equal);
                }
                Accumulate(bit + 1);
            }
            il.LoadArgument(0);
            il.OpCode(ILOpCode.Xor);
            il.OpCode(ILOpCode.Ret);
            md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
                S($"F{i:D3}"), Sig(0, 1, 8, 8), bodies.AddMethodBody(il, 4), MetadataTokens.ParameterHandle(1));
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
            var method = probe.GetMethod($"F{i:D3}")!;
            var results = inputs.Select(x => (int)method.Invoke(null, [x])!).ToArray();
            if (!results.SequenceEqual(inputs.Select(x => x ^ 255)))
                throw new InvalidDataException(fields[i].Row);
            var il = Convert.ToHexString(method.GetMethodBody()!.GetILAsByteArray()!);
            oracle.WriteLine($"{method.Name}\t{method.MetadataToken:X8}\t{il}\t{string.Join('\t', results)}");
        }
    }
}
