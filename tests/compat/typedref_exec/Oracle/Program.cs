using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
var metadata = new MetadataBuilder();
var bodies = new BlobBuilder();
var stream = new MethodBodyStreamEncoder(bodies);
var mvid = new Guid("4964aa1d-01ae-4b7a-a3f4-352a23671b84");
StringHandle Name(string name) => metadata.GetOrAddString(name);
metadata.AddModule(0, Name("TypedRefs.dll"), metadata.GetOrAddGuid(mvid), default, default);
metadata.AddAssembly(Name("TypedRefs"), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
var runtime = metadata.AddAssemblyReference(Name("System.Runtime"), new Version(10, 0, 0, 0),
    default, metadata.GetOrAddBlob(Convert.FromHexString("B03F5F7F11D50A3A")), 0, default);
TypeReferenceHandle SystemType(string name) => metadata.AddTypeReference(runtime, Name("System"), Name(name));
var objectType = SystemType("Object");
var i32 = SystemType("Int32");
var i64 = SystemType("Int64");
metadata.AddTypeDefinition(0, default, Name("<Module>"), default,
    MetadataTokens.FieldDefinitionHandle(1), MetadataTokens.MethodDefinitionHandle(1));
metadata.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
    default, Name("TypedCases"), objectType, MetadataTokens.FieldDefinitionHandle(1),
    MetadataTokens.MethodDefinitionHandle(1));
var scalar = metadata.GetOrAddBlob(new byte[] { 0, 1, 8, 8 }); // static int(int)
var byref = metadata.GetOrAddBlob(new byte[] { 0, 1, 8, 0x10, 8 }); // static int(ref int)
var locals = metadata.AddStandaloneSignature(metadata.GetOrAddBlob(new byte[] { 7, 1, 8 }));
var entries = new List<string>();
MethodDefinitionHandle Define(string name, InstructionEncoder il, bool local = false, bool helper = false)
{
    il.OpCode(ILOpCode.Ret);
    if (!helper) entries.Add(name);
    var flags = helper ? MethodAttributes.Private : MethodAttributes.Public;
    return metadata.AddMethodDefinition(flags | MethodAttributes.Static | MethodAttributes.HideBySig,
        MethodImplAttributes.IL, Name(name), helper ? byref : scalar,
        stream.AddMethodBody(il, 4, local ? locals : default, MethodBodyAttributes.InitLocals),
        MetadataTokens.ParameterHandle(1));
}

InstructionEncoder Code() => new(new BlobBuilder(), new ControlFlowBuilder());
void Make(InstructionEncoder il)
{
    il.OpCode(ILOpCode.Mkrefany);
    il.Token(i32);
}
void Extract(InstructionEncoder il, TypeReferenceHandle type)
{
    il.OpCode(ILOpCode.Refanyval);
    il.Token(type);
}
void Increment(InstructionEncoder il, int delta)
{
    il.OpCode(ILOpCode.Dup);
    il.OpCode(ILOpCode.Ldind_i4);
    il.LoadConstantI4(delta);
    il.OpCode(ILOpCode.Add);
    il.OpCode(ILOpCode.Stind_i4);
}

var read = Code();
read.LoadArgumentAddress(0);
Make(read);
Extract(read, i32);
read.OpCode(ILOpCode.Ldind_i4);
Define("Read", read);

var write = Code();
write.LoadArgument(0);
write.StoreLocal(0);
write.LoadLocalAddress(0);
Make(write);
Extract(write, i32);
Increment(write, 11);
write.LoadLocal(0);
Define("Write", write, local: true);

// Duplicate the typed reference itself. The second extraction must observe
// the write through the first, and both must point at the original argument.
var alias = Code();
alias.LoadArgumentAddress(0);
Make(alias);
alias.OpCode(ILOpCode.Dup);
Extract(alias, i32);
Increment(alias, -3);
Extract(alias, i32);
alias.OpCode(ILOpCode.Ldind_i4);
alias.LoadArgument(0);
alias.OpCode(ILOpCode.Add);
Define("Alias", alias);

var handle = Code();
handle.LoadArgumentAddress(0);
Make(handle);
handle.OpCode(ILOpCode.Dup);
handle.OpCode(ILOpCode.Refanytype);
handle.OpCode(ILOpCode.Pop);
Extract(handle, i32);
handle.OpCode(ILOpCode.Ldind_i4);
Define("Handle", handle);

var edit = Code();
edit.LoadArgument(0);
Make(edit);
Extract(edit, i32);
Increment(edit, 7);
edit.LoadArgument(0);
edit.OpCode(ILOpCode.Ldind_i4);
var helper = Define("Edit", edit, helper: true);
var cross = Code();
cross.LoadArgumentAddress(0);
cross.Call(helper);
cross.LoadArgument(0);
cross.OpCode(ILOpCode.Add);
Define("Cross", cross);

// Negative input attempts an incompatible extraction. Even with the result
// popped immediately, CoreCLR must report the failed type check.
var wrong = Code();
var success = wrong.DefineLabel();
wrong.LoadArgument(0);
wrong.LoadConstantI4(0);
wrong.Branch(ILOpCode.Bge_s, success);
wrong.LoadArgumentAddress(0);
Make(wrong);
Extract(wrong, i64);
wrong.OpCode(ILOpCode.Pop);
wrong.MarkLabel(success);
wrong.LoadArgumentAddress(0);
Make(wrong);
Extract(wrong, i32);
wrong.OpCode(ILOpCode.Ldind_i4);
Define("Wrong", wrong);

var builder = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(metadata),
    bodies, deterministicIdProvider: _ => new BlobContentId(mvid, 0));
var output = new BlobBuilder();
builder.Serialize(output);
byte[] image = output.ToArray();
File.WriteAllBytes("TypedRefs.dll", image);
var cases = Assembly.Load(image).GetType("TypedCases", true)!;
foreach (var method in cases.GetMethods(BindingFlags.DeclaredOnly | BindingFlags.Static |
                                       BindingFlags.Public | BindingFlags.NonPublic))
{
    var body = method.GetMethodBody()!;
    var il = body.GetILAsByteArray()!;
    if (body.LocalVariables.Count != (method.Name == "Write" ? 1 : 0) ||
        body.LocalVariables.Any(variable => variable.LocalType != typeof(int)))
        throw new InvalidDataException($"Unexpected local in {method.Name}");
    if (method.Name == "Read" && (il[2] != 0xc6 || il[7] != 0xc2 ||
        method.Module.ResolveType(BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(3))) != typeof(int) ||
        method.Module.ResolveType(BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(8))) != typeof(int)))
        throw new InvalidDataException("Expected mkrefany and refanyval Int32");
    if (method.Name == "Wrong" && (il[11] != 0xc2 ||
        method.Module.ResolveType(BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(12))) != typeof(long)))
        throw new InvalidDataException("Expected refanyval Int64 at IL_000B");
    if (method.Name == "Handle" && !il.AsSpan(8, 3).SequenceEqual(new byte[] { 0xfe, 0x1d, 0x26 }))
        throw new InvalidDataException("Expected refanytype and pop");
}

using var rows = new StreamWriter("rows.txt");
int count = 0, invalid = 0;
foreach (string name in entries)
{
    var invoke = cases.GetMethod(name)!.CreateDelegate<Func<int, int>>();
    rows.WriteLine(name);
    foreach (int x in new[] { 7, 1, -1, 0, int.MinValue, int.MaxValue, -7, 13 })
    {
        int value = 0, failure = 0;
        try
        {
            value = invoke(x);
            int expected = unchecked(name switch
            {
                "Write" => x + 11, "Alias" => 2 * (x - 3), "Cross" => 2 * (x + 7), _ => x
            });
            if (value != expected) throw new InvalidDataException($"{name}({x}) returned {value}");
        }
        catch (InvalidCastException) when (name == "Wrong" && x < 0)
        {
            failure = 1;
            ++invalid;
        }
        rows.WriteLine($"{x} {value} {failure}");
        ++count;
    }
}
if (invalid != 3) throw new InvalidDataException("Expected three invalid casts");
Console.WriteLine(Environment.Version);
Console.WriteLine($"methods={entries.Count} rows={count} invalid={invalid}");
