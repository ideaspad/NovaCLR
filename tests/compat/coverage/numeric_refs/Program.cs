using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

var moduleId = new Guid("237C3F56-4140-43F4-94F0-CEF41FDFC284");
var metadata = new MetadataBuilder();
StringHandle S(string text) => metadata.GetOrAddString(text);
BlobHandle Blob(params byte[] bytes) => metadata.GetOrAddBlob(bytes);
var il = new BlobBuilder();
var bodies = new MethodBodyStreamEncoder(il);
var version = new Version(10, 0, 0, 0);
metadata.AddModule(0, S("NumericRefs.dll"), metadata.GetOrAddGuid(moduleId), default, default);
metadata.AddAssembly(S("NumericRefs"), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
var core = metadata.AddAssemblyReference(S("System.Runtime"), version, default,
    Blob(0xb0,0x3f,0x5f,0x7f,0x11,0xd5,0x0a,0x3a), 0, default);
TypeReferenceHandle Type(string name) => metadata.AddTypeReference(core, S("System"), S(name));
var obj = Type("Object");
var single = Type("Single");
var dbl = Type("Double");
var half = Type("Half");
var str = Type("String");
var fields = MetadataTokens.FieldDefinitionHandle(1);
var methods = MetadataTokens.MethodDefinitionHandle(1);
metadata.AddTypeDefinition(TypeAttributes.NotPublic, default, S("<Module>"), default, fields, methods);
metadata.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
    default, S("DirectNumericCases"), obj, fields, methods);
void Emit(string name, Action<InstructionEncoder> emit, StandaloneSignatureHandle locals = default)
{
    var body = new BlobBuilder();
    var code = new InstructionEncoder(body);
    emit(code);
    code.OpCode(ILOpCode.Ret);
    var offset = bodies.AddMethodBody(code, maxStack: 4, localVariablesSignature: locals);
    metadata.AddMethodDefinition(MethodAttributes.Static | MethodAttributes.Public, MethodImplAttributes.IL,
        S(name), Blob(0, 1, 8, 8), offset, MetadataTokens.ParameterHandle(1));
}
void Basic()
{
    foreach (bool narrow in new[] {true, false})
    {
        var declaring = narrow ? single : dbl;
        byte tag = narrow ? (byte)12 : (byte)13;
        foreach (var op in new[]{"Equality", "Inequality", "LessThan", "LessThanOrEqual", "GreaterThan", "GreaterThanOrEqual"})
        {
            var member = metadata.AddMemberReference(declaring, S("op_" + op), Blob(0, 2, 2, tag, tag));
            foreach (bool nan in new[]{false,true})
            {
                Emit((narrow ? "Single" : "Double") + op + (nan ? "NaN" : "Zero"), code => {
                    code.LoadArgument(0);
                    code.OpCode(narrow ? ILOpCode.Conv_r4 : ILOpCode.Conv_r8);
                    if (narrow) code.LoadConstantR4(nan ? float.NaN : -0f);
                    else code.LoadConstantR8(nan ? double.NaN : -0d);
                    code.Call(member);
                });
            }
        }
    }
    var halfRef = checked((byte)((MetadataTokens.GetRowNumber(half) << 2) | 1));
    var halfLocals = metadata.AddStandaloneSignature(Blob(7,1,0x11,halfRef));
    var create = metadata.AddMemberReference(half, S("op_Explicit"), Blob(0,1,0x11,halfRef,12));
    var hash = metadata.AddMemberReference(half, S("GetHashCode"), Blob(0x20,0,8));
    var text = metadata.AddMemberReference(half, S("ToString"), Blob(0x20,0,14));
    var equal = metadata.AddMemberReference(half, S("Equals"), Blob(0x20,1,2,0x1c));
    var halfLength = metadata.AddMemberReference(str, S("get_Length"), Blob(0x20,0,8));
    foreach (var op in new[]{"GetHashCode", "ToString", "Equals"})
    {
        Emit("Half" + op, code => {
            code.LoadArgument(0);
            code.OpCode(ILOpCode.Conv_r4);
            code.Call(create);
            code.StoreLocal(0);
            code.LoadLocalAddress(0);
            if (op == "Equals")
            {
                code.LoadLocal(0);
                code.OpCode(ILOpCode.Box);
                code.Token(half);
                code.Call(equal);
            }
            else if (op == "ToString")
            {
                code.Call(text);
                code.OpCode(ILOpCode.Callvirt);
                code.Token(halfLength);
            }
            else code.Call(hash);
        }, halfLocals);
    }
}
Basic();
var numerics = metadata.AddAssemblyReference(S("System.Runtime.Numerics"), version, default,
    Blob(0xb0,0x3f,0x5f,0x7f,0x11,0xd5,0x0a,0x3a), 0, default);
var numberNamespace = S("System.Numerics");
var length = metadata.AddMemberReference(str, S("get_Length"), Blob(0x20,0,8));
byte EncodedType(TypeReferenceHandle type) => checked((byte)((MetadataTokens.GetRowNumber(type) << 2) | 1));
void Check(string name, EntityHandle declaring, byte[] signature, MemberReferenceHandle create)
{
    var local = metadata.AddStandaloneSignature(Blob([7,1,..signature]));
    var hash = metadata.AddMemberReference(declaring, S("GetHashCode"), Blob(0x20,0,8));
    var equal = metadata.AddMemberReference(declaring, S("Equals"), Blob(0x20,1,2,0x1c));
    var text = create.IsNil ? default : metadata.AddMemberReference(declaring, S("ToString"), Blob(0x20,0,14));
    foreach (var op in new[]{"GetHashCode", "ToString", "Equals"})
    {
        if (op == "ToString" && text.IsNil) continue;
        Emit(name + op, code => {
            if (create.IsNil)
            {
                code.LoadLocalAddress(0);
                code.OpCode(ILOpCode.Initobj);
                code.Token(declaring);
            }
            else
            {
                code.LoadArgument(0);
                code.Call(create);
                code.StoreLocal(0);
            }
            code.LoadLocalAddress(0);
            if (op == "Equals")
            {
                code.LoadLocal(0);
                code.OpCode(ILOpCode.Box);
                code.Token(declaring);
                code.Call(equal);
            }
            else if (op == "ToString")
            {
                code.Call(text);
                code.OpCode(ILOpCode.Callvirt);
                code.Token(length);
            }
            else
            {
                // Object hashes can vary across processes. Compare the value
                // obtained from two calls in the same process instead.
                code.Call(hash);
                code.LoadLocalAddress(0);
                code.Call(hash);
                code.OpCode(ILOpCode.Ceq);
            }
        }, local);
    }
}
foreach (string name in new[]{"Int128", "UInt128", "BigInteger", "Complex"})
{
    var declaring = name.EndsWith("128", StringComparison.Ordinal) ? Type(name) :
        metadata.AddTypeReference(numerics, numberNamespace, S(name));
    byte tag = name == "UInt128" ? (byte)9 : (byte)8;
    var create = metadata.AddMemberReference(declaring, S("op_Implicit"), Blob(0,1,0x11,EncodedType(declaring),tag));
    Check(name, declaring, [0x11,EncodedType(declaring)], create);
}
{
    var owner = metadata.AddTypeReference(core, numberNamespace, S("TotalOrderIeee754Comparer`1"));
    byte[] signature = [0x15,0x11,EncodedType(owner),1,13];
    Check("TotalOrder", metadata.AddTypeSpecification(Blob(signature)), signature, default);
}
var pe = new ManagedPEBuilder(new PEHeaderBuilder(imageCharacteristics: Characteristics.ExecutableImage | Characteristics.Dll),
    new MetadataRootBuilder(metadata), il, flags: CorFlags.ILOnly,
    deterministicIdProvider: _ => new BlobContentId(moduleId, 0));
var output = new BlobBuilder();
pe.Serialize(output);
File.WriteAllBytes("NumericRefs.dll", output.ToArray());
Console.WriteLine(Environment.Version);
System.Globalization.CultureInfo.CurrentCulture = System.Globalization.CultureInfo.InvariantCulture;
var assembly = Assembly.LoadFile(Path.GetFullPath("NumericRefs.dll"));
var inputs = new[]{0,1,-1,int.MinValue,int.MaxValue};
var decl = assembly.GetType("DirectNumericCases", true)!;
using var writer = new StreamWriter("cases.tsv", false, new System.Text.UTF8Encoding(false));
foreach (var method in decl.GetMethods(BindingFlags.Static | BindingFlags.Public).OrderBy(m => m.Name, StringComparer.Ordinal))
{
    var scores = inputs.Select(x => (int)method.Invoke(null, new object[]{x})!);
    writer.WriteLine(decl.Name + "\t" + method.Name + "\t" + string.Join("\t", scores));
}

