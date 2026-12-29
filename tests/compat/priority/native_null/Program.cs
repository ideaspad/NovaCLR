using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
const string owner = "NativeNull";

static byte[] Generate(bool negative)
{
    var md = new MetadataBuilder();
    var code = new BlobBuilder();
    var bodies = new MethodBodyStreamEncoder(code);
    string module = negative ? "Rejected" : "NativeNull";
    var id = new Guid(negative ? "1ca244c4-122d-42bc-b599-398193d3b8fe" : "d9ec4f44-8294-437f-81ae-8c08dce2882d");
    StringHandle Name(string s) => md.GetOrAddString(s);
    md.AddModule(0, Name(module + ".dll"), md.GetOrAddGuid(id), default, default);
    md.AddAssembly(Name(module), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
    var runtime = md.AddAssemblyReference(Name("System.Runtime"), new Version(10, 0, 0, 0),
        default, md.GetOrAddBlob(Convert.FromHexString("B03F5F7F11D50A3A")), 0, default);
    TypeReferenceHandle TypeRef(string s) => md.AddTypeReference(runtime, Name("System"), Name(s));
    md.AddTypeDefinition(0, default, Name("<Module>"), default, MetadataTokens.FieldDefinitionHandle(1),
        MetadataTokens.MethodDefinitionHandle(1));
    md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
        default, Name(owner), TypeRef("Object"), MetadataTokens.FieldDefinitionHandle(1),
        MetadataTokens.MethodDefinitionHandle(1));
    var signature = md.GetOrAddBlob(new byte[] { 0, 1, 8, 8 });
    void Define(string name, InstructionEncoder il, StandaloneSignatureHandle locals = default)
    {
        il.OpCode(ILOpCode.Ret);
        md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static,
            MethodImplAttributes.IL, Name(name), signature, bodies.AddMethodBody(il, 2, locals),
            MetadataTokens.ParameterHandle(1));
    }

    foreach (bool unsigned in new[] { false, true })
    {
        string prefix = unsigned ? "Unsigned" : "Signed";
        byte native = unsigned ? (byte)0x19 : (byte)0x18;
        var type = TypeRef(unsigned ? "UIntPtr" : "IntPtr");
        MemberReferenceHandle Reference(string name, params byte[] blob) =>
            md.AddMemberReference(type, Name(name), md.GetOrAddBlob(blob));
        var from = Reference("op_Explicit", 0, 1, native, 0x0f, 1);
        var to = Reference("op_Explicit", 0, 1, 0x0f, 1, native);
        InstructionEncoder Start(int value)
        {
            var il = new InstructionEncoder(new BlobBuilder());
            il.LoadConstantI4(value);
            il.OpCode(ILOpCode.Conv_u);
            return il;
        }
        if (!negative)
        {
            // Direct calls test the actual overloads instead of C#'s conv.u lowering.
            foreach (var op in new[] { "From", "To" })
            {
                var il = Start(0);
                il.Call(op == "From" ? from : to);
                il.OpCode(ILOpCode.Conv_i4);
                il.LoadArgument(0);
                il.OpCode(ILOpCode.Xor);
                Define(prefix + op, il);
            }
            continue;
        }

        // These methods are never loaded by the reference VM. Nonzero inputs
        // are rejected by the binding and no nonzero pointer is dereferenced.
        foreach (var op in new[] { "From", "To", "Ctor", "Instance", "Indirect" })
        {
            var il = Start(op == "Indirect" ? 0 : 1);
            StandaloneSignatureHandle locals = default;
            switch (op)
            {
                case "From": il.Call(from); break;
                case "To": il.Call(to); break;
                case "Ctor":
                    il.OpCode(ILOpCode.Newobj);
                    il.Token(Reference(".ctor", 0x20, 1, 1, 0x0f, 1));
                    break;
                case "Instance":
                    locals = md.AddStandaloneSignature(md.GetOrAddBlob(new byte[] { 7, 1, native }));
                    il.StoreLocal(0);
                    il.LoadLocalAddress(0);
                    il.Call(Reference("ToPointer", 0x20, 0, 0x0f, 1));
                    break;
                case "Indirect":
                    il.Call(to);
                    il.OpCode(ILOpCode.Ldind_i4);
                    break;
            }
            il.OpCode(ILOpCode.Conv_i4);
            Define(prefix + op, il, locals);
        }
    }
    var pe = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(md),
        code, deterministicIdProvider: _ => new BlobContentId(id, 0));
    var output = new BlobBuilder();
    pe.Serialize(output);
    return output.ToArray();
}

byte[] image = Generate(false);
File.WriteAllBytes("NativeNull.dll", image);
File.WriteAllBytes("Rejected.dll", Generate(true));
var cases = Assembly.Load(image).GetType(owner, true)!;
using var rows = new StreamWriter("cases.tsv");
using var sites = new StreamWriter("sites.tsv");
using var reader = new PEReader(new MemoryStream(image));
var metadata = reader.GetMetadataReader();
foreach (var name in new[] { "SignedFrom", "SignedTo", "UnsignedFrom", "UnsignedTo" })
{
    var method = cases.GetMethod(name)!;
    var il = method.GetMethodBody()!.GetILAsByteArray()!;
    var native = name.StartsWith("Signed", StringComparison.Ordinal) ? typeof(IntPtr) : typeof(UIntPtr);
    var pointer = typeof(void).MakePointerType();
    bool from = name.EndsWith("From", StringComparison.Ordinal);
    int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(3));
    var target = (MethodInfo)method.Module.ResolveMethod(token)!;
    if (il[0] != 0x16 || il[1] != 0xe0 || il[2] != 0x28 || token >> 24 != 10 ||
        !target.IsPublic || !target.IsStatic || target.DeclaringType != native || target.Name != "op_Explicit" ||
        target.GetParameters().Single().ParameterType != (from ? pointer : native) ||
        target.ReturnType != (from ? native : pointer))
        throw new InvalidDataException("Invalid pointer operator");
    var reference = metadata.GetMemberReference((MemberReferenceHandle)MetadataTokens.EntityHandle(token));
    string blob = Convert.ToHexString(metadata.GetBlobBytes(reference.Signature));
    sites.WriteLine($"{owner}::{name}\tIL_0002\t28\t{token:X8}\t{owner}::{name}\t{method.MetadataToken:X8}" +
                    $"\t{native.FullName}\t{target.Name}\t{blob}");
    var invoke = method.CreateDelegate<Func<int, int>>();
    var values = new[] { 0, 1, -1, int.MinValue, int.MaxValue }.Select(invoke);
    rows.WriteLine($"{owner}\t{name}\t{string.Join("\t", values)}");
}
Console.WriteLine($"{Environment.Version} 4");
