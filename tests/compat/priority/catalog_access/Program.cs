using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Security.Cryptography;
using System.Text;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (args.Length != 0 || Environment.Version.ToString() != "10.0.14")
    throw new InvalidOperationException("Use .NET 10.0.14");
var rows = File.ReadLines("fields.tsv").Select(line => line.Split('\t')).ToArray();
using var errors = new StreamWriter("reference-errors.tsv");
foreach (var batch in rows.GroupBy(row => row[0]))
{
    var fields = batch.ToArray();
    try { Generate(batch.Key, fields, errors); }
    catch (Exception ex)
    {
        errors.WriteLine($"{batch.Key}\t*\t{ex.GetType().FullName}");
        Console.Error.WriteLine($"{batch.Key}: {ex}");
    }
}
Console.WriteLine($"{Environment.Version} {rows.Length}");

static void Generate(string imageName, string[][] fields, TextWriter errors)
{
    const string runtime = "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a";
    var md = new MetadataBuilder();
    var code = new BlobBuilder();
    var bodies = new MethodBodyStreamEncoder(code);
    StringHandle S(string s) => md.GetOrAddString(s);
    BlobHandle Sig(params byte[] bytes) => md.GetOrAddBlob(bytes);
    byte[] seed = SHA256.HashData(Encoding.UTF8.GetBytes(string.Join("\n", fields.Select(f => string.Join('\t', f)))));
    md.AddModule(0, S(imageName + ".dll"), md.GetOrAddGuid(new Guid(seed.AsSpan(0, 16))), default, default);
    md.AddAssembly(S(imageName), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.Sha256);
    var owners = new Dictionary<(string, string), TypeReferenceHandle>();
    var refs = new Dictionary<string, AssemblyReferenceHandle>();
    TypeReferenceHandle Ref(string name, string library = runtime)
    {
        if (owners.TryGetValue((library, name), out var cached)) return cached;
        if (!refs.TryGetValue(library, out var assembly))
        {
            var identity = new AssemblyName(library);
            refs[library] = assembly = md.AddAssemblyReference(S(identity.Name!), identity.Version!, default,
                Sig(identity.GetPublicKeyToken()!), 0, default);
        }
        int plus = name.LastIndexOf('+');
        if (plus >= 0)
            return owners[(library, name)] = md.AddTypeReference(Ref(name[..plus], library), default, S(name[(plus + 1)..]));
        int dot = name.LastIndexOf('.');
        return owners[(library, name)] = md.AddTypeReference(assembly, S(name[..dot]), S(name[(dot + 1)..]));
    }

    byte Index(EntityHandle type) => checked((byte)CodedIndex.TypeDefOrRef(type));
    var firstMethod = MetadataTokens.MethodDefinitionHandle(1);
    var firstField = MetadataTokens.FieldDefinitionHandle(1);
    md.AddTypeDefinition(0, default, S("<Module>"), default, firstField, firstMethod);
    md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
        default, S(imageName), Ref("System.Object"), firstField, firstMethod);
    var type = Ref("System.Type");
    var info = Ref("System.Reflection.FieldInfo");
    var fromHandle = md.AddMemberReference(type, S("GetTypeFromHandle"),
        Sig(0, 1, 0x12, Index(type), 0x11, Index(Ref("System.RuntimeTypeHandle"))));
    var getField = md.AddMemberReference(type, S("GetField"), Sig(0x20, 1, 0x12, Index(info), 0x0e));
    var raw = md.AddMemberReference(info, S("GetRawConstantValue"), Sig(0x20, 0, 0x1c));
    var number = Ref("System.Int32");
    var character = Ref("System.Char");
    var missing = Ref("System.MissingFieldException");
    var locals = md.AddStandaloneSignature(Sig(7, 1, 8));
    MethodDefinitionHandle Emit(string name, InstructionEncoder il, bool local = false)
    {
        il.LoadArgument(0);
        il.OpCode(ILOpCode.Xor);
        il.OpCode(ILOpCode.Ret);
        return md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
            S(name), Sig(0, 1, 8, 8), bodies.AddMethodBody(il, 2, local ? locals : default),
            MetadataTokens.ParameterHandle(1));
    }

    foreach (var row in fields)
    {
        var owner = Ref(row[3], row[2]);
        bool isChar = row[5] == "Character";
        var signature = new BlobBuilder();
        signature.WriteByte(6);
        signature.WriteByte(isChar ? (byte)3 : (byte)0x11);
        if (!isChar) signature.WriteCompressedInteger(CodedIndex.TypeDefOrRef(owner));
        var field = md.AddMemberReference(owner, S(row[4]), md.GetOrAddBlob(signature));
        var il = new InstructionEncoder(new BlobBuilder());
        il.OpCode(ILOpCode.Ldtoken); il.Token(owner);
        il.Call(fromHandle);
        il.LoadString(md.GetOrAddUserString(row[4]));
        il.OpCode(ILOpCode.Callvirt); il.Token(getField);
        il.OpCode(ILOpCode.Callvirt); il.Token(raw);
        il.OpCode(ILOpCode.Unbox_any); il.Token(isChar ? character : number);
        Emit("R" + row[1], il);
        il = new InstructionEncoder(new BlobBuilder());
        il.OpCode(ILOpCode.Ldsfld); il.Token(field);
        var load = Emit("L" + row[1], il);

        // The CLR can resolve a missing field before entering the load body.
        // Catch in a separate caller, preserving the real field instruction.
        var flow = new ControlFlowBuilder();
        il = new InstructionEncoder(new BlobBuilder(), flow);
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
        flow.AddCatchRegion(start, handler, handler, done, missing);
        Emit("F" + row[1], il, true);
    }

    var pe = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(md), code,
        deterministicIdProvider: _ => BlobContentId.FromHash(seed));
    var image = new BlobBuilder();
    pe.Serialize(image);
    var bytes = image.ToArray();
    Directory.CreateDirectory(imageName);
    File.WriteAllBytes(Path.Combine(imageName, imageName + ".dll"), bytes);
    using var reader = new PEReader(new MemoryStream(bytes, false));
    var metadata = reader.GetMetadataReader();
    var probe = Assembly.Load(bytes).GetType(imageName, true)!;
    using var output = new StreamWriter(Path.Combine(imageName, "oracle.tsv"));
    int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
    foreach (var row in fields)
    {
        try
        {
            var owner = Assembly.Load(row[2]).GetType(row[3], true)!;
            var field = owner.GetField(row[4], BindingFlags.Static | BindingFlags.Public | BindingFlags.DeclaredOnly)!;
            bool isChar = row[5] == "Character";
            var actual = field.GetRawConstantValue();
            if (!field.IsLiteral || (isChar ? field.FieldType != typeof(char) || actual is not char :
                field.FieldType != owner || !owner.IsEnum || Enum.GetUnderlyingType(owner) != typeof(int) || actual is not int))
                throw new InvalidDataException("declaration mismatch");
            var value = Convert.ToInt32(actual);
            if (unchecked((uint)value) != uint.Parse(row[6], NumberStyles.HexNumber))
                throw new InvalidDataException("catalog value mismatch");
            var records = new List<string>();
            foreach (var prefix in "RLF")
            {
                var method = probe.GetMethod(prefix + row[1])!;
                var body = method.GetMethodBody()!;
                var il = body.GetILAsByteArray()!;
                if (prefix == 'R')
                {
                    int Token(int at) => BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(at));
                    if (method.Module.ResolveType(Token(1)) != owner || method.Module.ResolveString(Token(11)) != field.Name ||
                        method.Module.ResolveType(Token(26)) != (isChar ? typeof(char) : typeof(int)))
                        throw new InvalidDataException("reflection operand mismatch");
                }
                if (prefix == 'L')
                {
                    // A miss on a misspelled member or a wrong signature could
                    // otherwise give exactly the expected MissingFieldException.
                    int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(1));
                    if (il[0] != 0x7e || token >> 24 != 10) throw new InvalidDataException("missing ldsfld");
                    var member = metadata.GetMemberReference(MetadataTokens.MemberReferenceHandle(token & 0xffffff));
                    var sig = metadata.GetBlobReader(member.Signature);
                    if (member.Parent != owners[(row[2], row[3])] || metadata.GetString(member.Name) != row[4] ||
                        sig.ReadByte() != 6 || sig.ReadByte() != (isChar ? 3 : 0x11) ||
                        (!isChar && sig.ReadTypeHandle() != member.Parent) || sig.RemainingBytes != 0)
                        throw new InvalidDataException("field reference mismatch");
                }
                if (prefix == 'F')
                {
                    var clause = body.ExceptionHandlingClauses.Single();
                    if (clause.Flags != ExceptionHandlingClauseOptions.Clause || clause.CatchType != typeof(MissingFieldException)
                        || clause.TryOffset != 0 || clause.TryLength != 11 || clause.HandlerOffset != 11 || clause.HandlerLength != 5)
                        throw new InvalidDataException("exception region mismatch");
                }
                var call = method.CreateDelegate<Func<int, int>>();
                var results = new List<string>();
                foreach (var input in inputs)
                {
                    try
                    {
                        int result = call(input);
                        if (prefix == 'L' || result != ((prefix == 'R' ? value : 1) ^ input))
                            throw new InvalidDataException("reference mismatch");
                        results.Add(result.ToString());
                    }
                    catch (MissingFieldException) when (prefix == 'L') { results.Add("MissingFieldException"); }
                }
                records.Add($"{method.Name}\t{method.MetadataToken:X8}\t{Convert.ToHexString(il)}\t{string.Join('\t', results)}");
            }
            foreach (var record in records) output.WriteLine(record);
        }
        catch (Exception ex)
        {
            errors.WriteLine($"{imageName}\t{row[1]}\t{ex.GetType().FullName}");
            Console.Error.WriteLine($"{imageName} {row[1]} {row[3]}.{row[4]}: {ex}");
        }
    }
}
