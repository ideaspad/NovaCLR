using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

// C# overload resolution may prefer a ReadOnlySpan receiver even when the
// expression is writable. Use the actual Span<T> declarations explicitly.
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
var md = new MetadataBuilder();
var bodies = new BlobBuilder();
var stream = new MethodBodyStreamEncoder(bodies);
var id = new Guid("d4d4d6dc-fede-45a6-bff9-89c486afa69e");
StringHandle Name(string name) => md.GetOrAddString(name);
md.AddModule(0, Name("SpanRefs.dll"), md.GetOrAddGuid(id), default, default);
md.AddAssembly(Name("SpanRefs"), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
AssemblyReferenceHandle Library(string name, string key) =>
    md.AddAssemblyReference(Name(name), new Version(10, 0, 0, 0), default,
        md.GetOrAddBlob(Convert.FromHexString(key)), 0, default);
var runtime = Library("System.Runtime", "b03f5f7f11d50a3a");
var memory = Library("System.Memory", "cc7b13ffcd2ddd51");
var collections = Library("System.Collections", "b03f5f7f11d50a3a");
var ext = md.AddTypeReference(memory, Name("System"), Name("MemoryExtensions"));
var i32 = md.AddTypeReference(runtime, Name("System"), Name("Int32"));
var obj = md.AddTypeReference(runtime, Name("System"), Name("Object"));
var fields = MetadataTokens.FieldDefinitionHandle(1);
var methods = MetadataTokens.MethodDefinitionHandle(1);
md.AddTypeDefinition(0, default, Name("<Module>"), default, fields, methods);
md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
    default, Name("SpanRefs"), obj, fields, methods);
var scalar = md.GetOrAddBlob(new byte[] { 0, 1, 8, 8 });
// Two slots: int[] backing storage, int overlap offset.
var locals = md.AddStandaloneSignature(md.GetOrAddBlob(new byte[] { 7, 2, 0x1d, 8, 8 }));
byte TypeCode(string ns, string name)
{
    var type = md.AddTypeReference(runtime, Name(ns), Name(name));
    int index = CodedIndex.TypeDefOrRef(type);
    return index < 128 ? (byte)index : throw new InvalidDataException("Expected one-byte TypeDefOrRef");
}
byte writable = TypeCode("System", "Span`1");
byte readable = TypeCode("System", "ReadOnlySpan`1");
byte equality = TypeCode("System.Collections.Generic", "IEqualityComparer`1");
byte comparable = TypeCode("System", "IComparable`1");
byte search = TypeCode("System.Buffers", "SearchValues`1");
byte comparer = TypeCode("System.Collections.Generic", "IComparer`1");
byte defaults = checked((byte)CodedIndex.TypeDefOrRef(
    md.AddTypeReference(collections, Name("System.Collections.Generic"), Name("Comparer`1"))));
var nullError = md.AddTypeReference(runtime, Name("System"), Name("ArgumentNullException"));
MemberReferenceHandle Constructor(byte type, bool slice = false)
{
    var owner = md.AddTypeSpecification(md.GetOrAddBlob(new byte[] { 0x15, 0x11, type, 1, 8 }));
    byte[] signature = slice ? [0x20, 3, 1, 0x1d, 0x13, 0, 8, 8] : [0x20, 1, 1, 0x1d, 0x13, 0];
    return md.AddMemberReference(owner, Name(".ctor"), md.GetOrAddBlob(signature));
}
var spanCtor = Constructor(writable);
var readCtor = Constructor(readable);
var sliceCtor = Constructor(readable, true);
var comparerSpec = md.AddTypeSpecification(md.GetOrAddBlob(new byte[] { 0x15, 0x12, defaults, 1, 8 }));
var getDefault = md.AddMemberReference(comparerSpec, Name("get_Default"),
    md.GetOrAddBlob(new byte[] { 0, 0, 0x15, 0x12, defaults, 1, 0x13, 0 }));
var entries = new List<string>();
var sites = new List<string>();

void Emit(string name, string operands, bool boolean)
{
    bool binary = name == "BinarySearch" && operands == "X";
    bool useComparer = name == "BinarySearch" && operands == "XD";
    bool rejectsNull = operands is "S" or "I";
    bool overlap = name == "Overlaps";
    byte arity = binary || useComparer ? (byte)2 : (byte)1;
    var signature = new List<byte> { 0x10, arity, (byte)(1 + operands.Length), boolean ? (byte)2 : (byte)8,
                                     0x15, 0x11, writable, 1, 0x1e, 0 };
    var flow = new ControlFlowBuilder();
    var il = new InstructionEncoder(new BlobBuilder(), flow);
    var start = il.DefineLabel();
    var handler = il.DefineLabel();
    var done = il.DefineLabel();
    void ArrayOf(params int?[] elements)
    {
        il.LoadConstantI4(elements.Length);
        il.OpCode(ILOpCode.Newarr);
        il.Token(i32);
        for (int i = 0; i < elements.Length; ++i)
        {
            il.OpCode(ILOpCode.Dup);
            il.LoadConstantI4(i);
            if (elements[i] is int element) il.LoadConstantI4(element);
            else il.LoadArgument(0);
            il.OpCode(ILOpCode.Stelem_i4);
        }
    }
    void Construct(MemberReferenceHandle constructor)
    {
        il.OpCode(ILOpCode.Newobj);
        il.Token(constructor);
    }
    ArrayOf(-2, -1, 0, 1, 3);
    il.StoreLocal(0);
    if (rejectsNull) il.MarkLabel(start);
    il.LoadLocal(0);
    Construct(spanCtor);
    foreach (char operand in operands)
    {
        switch (operand)
        {
            case 'R':
                signature.AddRange([0x15, 0x11, readable, 1, 0x1e, 0]);
                if (overlap)
                {
                    il.LoadLocal(0);
                    il.LoadArgument(0);
                    il.LoadConstantI4(3);
                    il.OpCode(ILOpCode.And);
                    il.LoadConstantI4(1);
                    Construct(sliceCtor);
                }
                else
                {
                    ArrayOf(null, 0);
                    Construct(readCtor);
                }
                break;
            case 'C':
            case 'I':
            case 'S':
                byte type = operand == 'S' ? search : operand == 'I' ? comparable : equality;
                signature.AddRange([0x15, 0x12, type, 1, 0x1e, 0]);
                il.OpCode(ILOpCode.Ldnull);
                break;
            case 'D':
                signature.AddRange([0x1e, 1]);
                il.Call(getDefault);
                break;
            case 'O':
                signature.AddRange([0x10, 8]);
                il.LoadLocalAddress(1);
                break;
            default:
                signature.AddRange([0x1e, binary ? (byte)1 : (byte)0]);
                if (operand == 'X') il.LoadArgument(0);
                else il.LoadConstantI4(operand switch { 'A' => -2, 'B' => 3, _ => throw new InvalidDataException() });
                break;
        }
    }
    var member = md.AddMemberReference(ext, Name(name), md.GetOrAddBlob(signature.ToArray()));
    byte[] args = useComparer ? [0x0a, 2, 8, 0x15, 0x12, comparer, 1, 8]
                              : binary ? [0x0a, 2, 8, 8] : [0x0a, 1, 8];
    var spec = md.AddMethodSpecification(member, md.GetOrAddBlob(args));
    int offset = il.Offset;
    il.Call(spec);
    if (rejectsNull)
    {
        il.OpCode(ILOpCode.Pop);
        il.LoadConstantI4(-3);
        il.StoreLocal(1);
        il.Branch(ILOpCode.Leave_s, done);
        il.MarkLabel(handler);
        il.OpCode(ILOpCode.Pop);
        il.LoadConstantI4(37);
        il.StoreLocal(1);
        il.Branch(ILOpCode.Leave_s, done);
        il.MarkLabel(done);
        il.LoadLocal(1);
        flow.AddCatchRegion(start, handler, handler, done, nullError);
    }
    if (operands.Contains('O'))
    {
        il.LoadLocal(1);
        il.OpCode(ILOpCode.Xor);
    }
    il.OpCode(ILOpCode.Ret);
    string wrapper = name + "_" + operands;
    var method = md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
        Name(wrapper), scalar, stream.AddMethodBody(il, 5, locals), MetadataTokens.ParameterHandle(1));
    entries.Add(wrapper);
    string caller = "SpanRefs::" + wrapper;
    sites.Add($"{caller}\tIL_{offset:X4}\t28\t{MetadataTokens.GetToken(spec):X8}\t{caller}\t{MetadataTokens.GetToken(method):X8}");
}

Emit("BinarySearch", "X", false);
Emit("BinarySearch", "I", false);
Emit("Contains", "X", true);
foreach (var name in new[] { "Count", "IndexOf", "LastIndexOf" })
{
    Emit(name, "X", false);
    Emit(name, "R", false);
}
foreach (var name in new[] { "SequenceCompareTo", "StartsWith", "EndsWith" })
    Emit(name, "R", name != "SequenceCompareTo");
foreach (var name in new[] { "CommonPrefixLength", "SequenceEqual" })
{
    Emit(name, "R", name == "SequenceEqual");
    Emit(name, "RC", name == "SequenceEqual");
}
Emit("Overlaps", "R", true);
Emit("Overlaps", "RO", true);
foreach (var prefix in new[] { "ContainsAny", "IndexOfAny", "LastIndexOfAny" })
{
    bool test = prefix == "ContainsAny";
    foreach (string values in new[] { "R", "XA", "XAB" })
    {
        Emit(prefix, values, test);
        Emit(prefix + "Except", values, test);
    }
    Emit(prefix + "Except", "X", test);
    Emit(prefix, "S", test);
    Emit(prefix + "Except", "S", test);
    Emit(prefix + "InRange", "XB", test);
    Emit(prefix + "ExceptInRange", "XB", test);
}
Emit("BinarySearch", "XD", false);
// C# also prefers ReadOnlySpan<char> for the two enumerators. Emit a
// writable call directly and observe the first rune or line, including
// surrogate pairs and a line break at the start of the view.
var character = md.AddTypeReference(runtime, Name("System"), Name("Char"));
var charSpan = md.AddTypeSpecification(md.GetOrAddBlob(new byte[] { 0x15, 0x11, writable, 1, 3 }));
var charCtor = md.AddMemberReference(charSpan, Name(".ctor"),
    md.GetOrAddBlob(new byte[] { 0x20, 1, 1, 0x1d, 0x13, 0 }));
var rune = md.AddTypeReference(runtime, Name("System.Text"), Name("Rune"));
byte Code(TypeReferenceHandle handle) => checked((byte)CodedIndex.TypeDefOrRef(handle));
foreach (bool runes in new[] { true, false })
{
    string name = runes ? "EnumerateRunes" : "EnumerateLines";
    var iterator = md.AddTypeReference(memory, Name("System.Text"),
        Name(runes ? "SpanRuneEnumerator" : "SpanLineEnumerator"));
    byte[] item = runes ? [0x11, Code(rune)] : [0x15, 0x11, readable, 1, 3];
    var localTypes = md.AddStandaloneSignature(md.GetOrAddBlob(
        (byte[])[7, 2, 0x11, Code(iterator), ..item]));
    var target = md.AddMemberReference(ext, Name(name), md.GetOrAddBlob(
        new byte[] { 0, 1, 0x11, Code(iterator), 0x15, 0x11, writable, 1, 3 }));
    var move = md.AddMemberReference(iterator, Name("MoveNext"), md.GetOrAddBlob(new byte[] { 0x20, 0, 2 }));
    var current = md.AddMemberReference(iterator, Name("get_Current"),
        md.GetOrAddBlob((byte[])[0x20, 0, ..item]));
    EntityHandle owner = runes ? rune : md.AddTypeSpecification(md.GetOrAddBlob(item));
    var read = md.AddMemberReference(owner, Name(runes ? "get_Value" : "get_Length"),
        md.GetOrAddBlob(new byte[] { 0x20, 0, 8 }));
    var il = new InstructionEncoder(new BlobBuilder());
    il.LoadConstantI4(2);
    il.OpCode(ILOpCode.Newarr);
    il.Token(character);
    // The first code unit is A or a high surrogate, LF or A respectively.
    il.OpCode(ILOpCode.Dup);
    il.LoadConstantI4(0);
    il.LoadArgument(0);
    il.LoadConstantI4(1);
    il.OpCode(ILOpCode.And);
    il.LoadConstantI4(runes ? 0xd800 - 'A' : 'A' - '\n');
    il.OpCode(ILOpCode.Mul);
    il.LoadConstantI4(runes ? 'A' : '\n');
    il.OpCode(ILOpCode.Add);
    il.OpCode(ILOpCode.Stelem_i2);
    il.OpCode(ILOpCode.Dup);
    il.LoadConstantI4(1);
    il.LoadConstantI4(runes ? 0xdc00 : '\r');
    il.OpCode(ILOpCode.Stelem_i2);
    il.OpCode(ILOpCode.Newobj);
    il.Token(charCtor);
    int offset = il.Offset;
    il.Call(target);
    il.StoreLocal(0);
    il.LoadLocalAddress(0);
    il.Call(move);
    il.OpCode(ILOpCode.Pop);
    il.LoadLocalAddress(0);
    il.Call(current);
    il.StoreLocal(1);
    il.LoadLocalAddress(1);
    il.Call(read);
    il.OpCode(ILOpCode.Ret);
    var method = md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
        Name(name), scalar, stream.AddMethodBody(il, 5, localTypes), MetadataTokens.ParameterHandle(1));
    entries.Add(name);
    string caller = "SpanRefs::" + name;
    sites.Add($"{caller}\tIL_{offset:X4}\t28\t{MetadataTokens.GetToken(target):X8}\t{caller}\t{MetadataTokens.GetToken(method):X8}");
}
var pe = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(md),
    bodies, deterministicIdProvider: _ => new BlobContentId(id, 0));
var data = new BlobBuilder();
pe.Serialize(data);
byte[] image = data.ToArray();
File.WriteAllBytes("SpanRefs.dll", image);
var type = Assembly.Load(image).GetType("SpanRefs", true)!;
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
using var output = File.CreateText("cases.tsv");
foreach (string entry in entries)
{
    var run = type.GetMethod(entry)!.CreateDelegate<Func<int, int>>();
    output.WriteLine($"SpanRefs\t{entry}\t{string.Join("\t", inputs.Select(run))}");
}
File.WriteAllLines("sites.tsv", sites);
Console.WriteLine($"{Environment.Version} {entries.Count}");
