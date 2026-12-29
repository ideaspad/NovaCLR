using System;
using System.Buffers.Binary;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

// The oracle emits ordinary MemberRefs, including derived qualifiers that
// C# normally drops. The implementation DLL is never modified.
if (Environment.Version != new Version(10, 0, 14)) throw new InvalidOperationException();
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
const string entry = "CalendarClockCases";
var md = new MetadataBuilder();
var code = new BlobBuilder();
var stream = new MethodBodyStreamEncoder(code);
var id = new Guid("433302bf-f9a9-4d36-a01c-659d211f21e3");
StringHandle Name(string text) => md.GetOrAddString(text);
BlobHandle Sig(params byte[] signature) => md.GetOrAddBlob(signature);
md.AddModule(0, Name(entry + ".dll"), md.GetOrAddGuid(id), default, default);
md.AddAssembly(Name(entry), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.None);
var runtime = md.AddAssemblyReference(Name("System.Runtime"), new Version(10, 0, 0, 0), default,
    md.GetOrAddBlob(Convert.FromHexString("B03F5F7F11D50A3A")), 0, default);
var references = new Dictionary<Type, TypeReferenceHandle>();
TypeReferenceHandle Ref(Type type)
{
    if (!references.TryGetValue(type, out var handle))
    {
        handle = md.AddTypeReference(runtime, Name(type.Namespace!), Name(type.Name));
        references.Add(type, handle);
    }
    return handle;
}
byte TypeTag(Type type) => checked((byte)CodedIndex.TypeDefOrRef(Ref(type)));
MemberReferenceHandle Member(Type owner, string name, params byte[] sig) =>
    md.AddMemberReference(Ref(owner), Name(name), Sig(sig));
var first = MetadataTokens.MethodDefinitionHandle(1);
var field = MetadataTokens.FieldDefinitionHandle(1);
md.AddTypeDefinition(0, default, Name("<Module>"), default, field, first);
md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
    default, Name(entry), Ref(typeof(object)), field, first);

Type[] concrete =
[
    typeof(GregorianCalendar), typeof(JulianCalendar), typeof(HebrewCalendar), typeof(HijriCalendar),
    typeof(JapaneseCalendar), typeof(KoreanCalendar), typeof(TaiwanCalendar), typeof(ThaiBuddhistCalendar),
    typeof(PersianCalendar), typeof(UmAlQuraCalendar), typeof(ChineseLunisolarCalendar),
    typeof(JapaneseLunisolarCalendar), typeof(KoreanLunisolarCalendar), typeof(TaiwanLunisolarCalendar)
];
string[] methods = ["GetHour", "GetMinute", "GetSecond", "GetMilliseconds", "get_IsReadOnly"];
var clock = Member(typeof(DateTime), ".ctor", 0x20, 2, 1, 10, 0x11, TypeTag(typeof(DateTimeKind)));
var readOnly = Member(typeof(Calendar), "ReadOnly", 0, 1, 0x12, TypeTag(typeof(Calendar)), 0x12, TypeTag(typeof(Calendar)));
var members = new Dictionary<(Type Type, string Method), MemberReferenceHandle>();
MemberReferenceHandle Reader(Type owner, string method)
{
    if (!members.TryGetValue((owner, method), out var member))
    {
        member = method == "get_IsReadOnly" ? Member(owner, method, 0x20, 0, 2) :
            Member(owner, method, 0x20, 1, method == "GetMilliseconds" ? (byte)13 : (byte)8,
                   0x11, TypeTag(typeof(DateTime)));
        members.Add((owner, method), member);
    }
    return member;
}

var sites = new List<(string Test, int Offset, ILOpCode Op, int Member, string Method, string Outcome)>();
void Invoke(InstructionEncoder il, string test, Type owner, string method, ILOpCode op, string outcome = "return")
{
    var member = Reader(owner, method);
    sites.Add((test, il.Offset, op, MetadataTokens.GetToken(member), method, outcome));
    il.OpCode(op);
    il.Token(member);
    if (method == "GetMilliseconds") il.OpCode(ILOpCode.Conv_i4);
}
void Publish(string name, InstructionEncoder il, StandaloneSignatureHandle locals)
{
    md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
        Name(name), Sig(0, 1, 8, 8), stream.AddMethodBody(il, 4, locals), MetadataTokens.ParameterHandle(1));
}
foreach (var type in concrete)
{
    var ctor = Member(type, ".ctor", 0x20, 0, 1);
    var locals = md.AddStandaloneSignature(Sig(7, 2, 0x11, TypeTag(typeof(DateTime)), 0x12, TypeTag(type)));
    foreach (var mode in new[] { "Base", "Inherited", "Direct" })
    {
        string name = type.Name + mode;
        var owner = mode == "Base" ? typeof(Calendar) : type;
        var op = mode == "Direct" ? ILOpCode.Call : ILOpCode.Callvirt;
        var il = new InstructionEncoder(new BlobBuilder());
        il.LoadConstantI8(new DateTime(2024, 2, 29, 23, 59, 59, 999).Ticks);
        il.LoadArgument(0);
        il.OpCode(ILOpCode.Conv_i8);
        il.LoadConstantI8(99731);
        il.OpCode(ILOpCode.Mul);
        il.OpCode(ILOpCode.Add);
        il.LoadConstantI4(mode == "Base" ? 0 : mode == "Inherited" ? 1 : 2);
        il.OpCode(ILOpCode.Newobj);
        il.Token(clock);
        il.StoreLocal(0);
        il.OpCode(ILOpCode.Newobj);
        il.Token(ctor);
        il.StoreLocal(1);
        il.LoadArgument(0);
        foreach (var method in methods)
        {
            il.LoadConstantI4(31);
            il.OpCode(ILOpCode.Mul);
            il.LoadLocal(1);
            if (method != "get_IsReadOnly") il.LoadLocal(0);
            Invoke(il, name, owner, method, op);
            il.OpCode(ILOpCode.Add);
        }
        // The readonly copy must not affect the original receiver.
        il.LoadLocal(1);
        il.Call(readOnly);
        Invoke(il, name, typeof(Calendar), "get_IsReadOnly", ILOpCode.Callvirt);
        il.OpCode(ILOpCode.Add);
        il.LoadConstantI4(2);
        il.OpCode(ILOpCode.Mul);
        il.LoadLocal(1);
        Invoke(il, name, owner, "get_IsReadOnly", op);
        il.OpCode(ILOpCode.Add);
        il.OpCode(ILOpCode.Ret);
        Publish(name, il, locals);
    }
}

foreach (string method in methods)
foreach (var op in new[] { ILOpCode.Call, ILOpCode.Callvirt })
{
    // ldnull; call may enter a method whose body never dereferences this.
    // For the field reader the fault must instead come from ldfld.
    string name = "Null" + method + op;
    var flow = new ControlFlowBuilder();
    var il = new InstructionEncoder(new BlobBuilder(), flow);
    var start = il.DefineLabel();
    var handler = il.DefineLabel();
    var end = il.DefineLabel();
    il.MarkLabel(start);
    il.LoadArgument(0);
    il.OpCode(ILOpCode.Ldnull);
    if (method != "get_IsReadOnly")
    {
        il.LoadConstantI8(DateTime.MaxValue.Ticks);
        il.LoadConstantI4(1);
        il.OpCode(ILOpCode.Newobj);
        il.Token(clock);
    }
    Invoke(il, name, typeof(Calendar), method, op,
        op == ILOpCode.Callvirt ? "skip" : method == "get_IsReadOnly" ? "unwind" : "return");
    il.OpCode(ILOpCode.Xor);
    il.StoreLocal(0);
    il.Branch(ILOpCode.Leave_s, end);
    il.MarkLabel(handler);
    il.OpCode(ILOpCode.Pop);
    il.LoadArgument(0);
    il.LoadConstantI4(1113);
    il.OpCode(ILOpCode.Xor);
    il.StoreLocal(0);
    il.Branch(ILOpCode.Leave_s, end);
    il.MarkLabel(end);
    il.LoadLocal(0);
    il.OpCode(ILOpCode.Ret);
    flow.AddCatchRegion(start, handler, handler, end, Ref(typeof(NullReferenceException)));
    Publish(name, il, md.AddStandaloneSignature(Sig(7, 1, 8)));
}

// Neither a same-sized TimeSpan nor an incompatible inherited qualifier
// grants permission to enter a Calendar method.
var bad = new List<(string Name, int Site, int Token)>();
foreach (string name in new[] { "WrongDate", "WrongReceiver" })
{
    var il = new InstructionEncoder(new BlobBuilder());
    il.OpCode(ILOpCode.Newobj);
    il.Token(Member(typeof(JulianCalendar), ".ctor", 0x20, 0, 1));
    il.LoadConstantI8(0);
    var value = name == "WrongDate" ? typeof(TimeSpan) : typeof(DateTime);
    il.OpCode(ILOpCode.Newobj);
    il.Token(Member(value, ".ctor", 0x20, 1, 1, 10));
    var owner = name == "WrongDate" ? typeof(Calendar) : typeof(GregorianCalendar);
    var target = Member(owner, "GetHour", 0x20, 1, 8, 0x11, TypeTag(value));
    bad.Add((name, il.Offset, MetadataTokens.GetToken(target)));
    il.OpCode(ILOpCode.Callvirt);
    il.Token(target);
    il.OpCode(ILOpCode.Ret);
    Publish(name, il, default);
}

var pe = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(md), code,
    deterministicIdProvider: _ => new BlobContentId(id, 0));
var buffer = new BlobBuilder();
pe.Serialize(buffer);
var bytes = buffer.ToArray();
File.WriteAllBytes(entry + ".dll", bytes);
var suite = Assembly.Load(bytes).GetType(entry, true)!;
using var reader = new PEReader(new MemoryStream(bytes, writable: false));
var metadata = reader.GetMetadataReader();
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
using var values = new StreamWriter("cases.tsv");
using var calls = new StreamWriter("sites.tsv");
using var rejected = new StreamWriter("rejected.tsv");
foreach (var item in bad)
{
    var method = suite.GetMethod(item.Name)!;
    if (item.Name == "WrongDate")
    {
        try
        {
            method.CreateDelegate<Func<int, int>>()(0);
            throw new InvalidDataException("TimeSpan was accepted as DateTime.");
        }
        catch (MissingMethodException) { }
    }
    else
    {
        // Only inspect the incompatible IL. Do not execute it on the oracle.
        var body = method.GetMethodBody()!.GetILAsByteArray()!;
        var receiver = method.Module.ResolveMethod(BinaryPrimitives.ReadInt32LittleEndian(body.AsSpan(1)))!;
        var reference = metadata.GetMemberReference(MetadataTokens.MemberReferenceHandle(item.Token & 0xffffff));
        if (receiver.DeclaringType != typeof(JulianCalendar) ||
            BinaryPrimitives.ReadInt32LittleEndian(body.AsSpan(item.Site + 1)) != item.Token ||
            reference.Parent != Ref(typeof(GregorianCalendar)) ||
            typeof(GregorianCalendar).IsAssignableFrom(receiver.DeclaringType))
            throw new InvalidDataException("Invalid negative receiver fixture.");
    }
    rejected.WriteLine($"{item.Name}\tIL_{item.Site:X4}");
}
var seen = new HashSet<string>();
foreach (var site in sites)
{
    var method = suite.GetMethod(site.Test)!;
    var body = method.GetMethodBody()!.GetILAsByteArray()!;
    int token = BinaryPrimitives.ReadInt32LittleEndian(body.AsSpan(site.Offset + 1));
    if (token != site.Member || body[site.Offset] != (byte)site.Op ||
        method.Module.ResolveMethod(token) is not MethodInfo target ||
        target.Name != site.Method || target.DeclaringType != typeof(Calendar))
        throw new InvalidDataException("Unexpected inherited method.");
    if (seen.Add(site.Test))
        values.WriteLine($"{entry}\t{site.Test}\t{string.Join('\t', inputs.Select(method.CreateDelegate<Func<int, int>>()))}");
    calls.WriteLine($"{entry}::{site.Test}\t{method.MetadataToken:X8}\tIL_{site.Offset:X4}\t{(int)site.Op:X2}\t" +
        $"{token:X8}\t{target.MetadataToken:X8}\t{target.Name}\t{site.Outcome}");
}
using var edges = new StreamWriter("children.tsv");
var state = typeof(Calendar).GetProperty(nameof(Calendar.IsReadOnly))!.GetMethod!;
var stateIL = state.GetMethodBody()!.GetILAsByteArray()!;
if (stateIL[1] != (byte)ILOpCode.Ldfld ||
    state.Module.ResolveField(BinaryPrimitives.ReadInt32LittleEndian(stateIL.AsSpan(2))) is not FieldInfo fieldInfo ||
    fieldInfo.DeclaringType != typeof(Calendar) || fieldInfo.Name != "_isReadOnly" || fieldInfo.FieldType != typeof(bool))
    throw new InvalidDataException("Unexpected Calendar readonly field.");
foreach (var name in methods[..4])
{
    var root = typeof(Calendar).GetMethod(name, [typeof(DateTime)])!;
    var property = name == "GetMilliseconds" ? "get_Millisecond" : "get_" + name[3..];
    var part = Child(root, 2, property);
    Child(part, 1, "get_UTicks");
}
MethodInfo Child(MethodInfo caller, int offset, string expected)
{
    var body = caller.GetMethodBody()!.GetILAsByteArray()!;
    if (body[offset] != (byte)ILOpCode.Call ||
        caller.Module.ResolveMethod(BinaryPrimitives.ReadInt32LittleEndian(body.AsSpan(offset + 1))) is not MethodInfo child ||
        child.Name != expected || child.DeclaringType != typeof(DateTime))
        throw new InvalidDataException("Unexpected date getter chain.");
    edges.WriteLine($"{caller.MetadataToken:X8}\tIL_{offset:X4}\t{child.MetadataToken:X8}\t{child.Name}");
    return child;
}
Console.WriteLine($"{Environment.Version} {seen.Count} {seen.Count * inputs.Length}");
