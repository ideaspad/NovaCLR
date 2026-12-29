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

if (Environment.Version != new Version(10, 0, 14))
    throw new InvalidOperationException("Expected .NET 10.0.14.");
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
bool wrongResult = args is ["--wrong-result"];
bool wrongReceiver = args is ["--wrong-receiver"];
bool wrongOwner = args is ["--wrong-owner"];
bool invalidCase = wrongResult || wrongReceiver || wrongOwner;
if (!invalidCase && args.Length != 0) throw new ArgumentException("Invalid oracle option.");
if (!invalidCase) GregorianOverrides.Run();

// C# emits the base Calendar slot for a virtual call. Give the concrete
// override its own MemberRef, and exercise both call and callvirt on that token.
var md = new MetadataBuilder();
var code = new BlobBuilder();
var stream = new MethodBodyStreamEncoder(code);
var id = new Guid(wrongResult ? "4f5a5c97-3761-4412-a1e8-17fbc0708fbe" :
                  wrongReceiver ? "755c63b1-51ac-4b6c-a400-72ba9a64c222" :
                  wrongOwner ? "b633ba80-36dc-427e-a549-34b5d43cb149" : "a3a5a7b8-71a3-4951-8cbe-9e2d466daf70");
const string entry = "CalendarOverrideCases";
StringHandle Name(string text) => md.GetOrAddString(text);
BlobHandle Signature(params byte[] signature) => md.GetOrAddBlob(signature);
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

var field = MetadataTokens.FieldDefinitionHandle(1);
var first = MetadataTokens.MethodDefinitionHandle(1);
md.AddTypeDefinition(0, default, Name("<Module>"), default, field, first);
md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
    default, Name(entry), Ref(typeof(object)), field, first);

var cases = new List<(string Name, int Site, int Token, ILOpCode Call, MethodInfo Declaration, MethodInfo Target)>();
Type[] calendars =
[
    typeof(GregorianCalendar), typeof(JulianCalendar), typeof(HebrewCalendar), typeof(HijriCalendar),
    typeof(JapaneseCalendar), typeof(KoreanCalendar), typeof(TaiwanCalendar), typeof(ThaiBuddhistCalendar),
    typeof(PersianCalendar), typeof(UmAlQuraCalendar), typeof(ChineseLunisolarCalendar),
    typeof(JapaneseLunisolarCalendar), typeof(KoreanLunisolarCalendar), typeof(TaiwanLunisolarCalendar)
];
var result = checked((byte)CodedIndex.TypeDefOrRef(Ref(wrongResult ? typeof(DayOfWeek) : typeof(CalendarAlgorithmType))));
var local = md.AddStandaloneSignature(Signature(7, 1, 8));
var slot = typeof(Calendar).GetProperty(nameof(Calendar.AlgorithmType))!.GetMethod!;
MemberReferenceHandle Getter(Type type) =>
    md.AddMemberReference(Ref(type), Name(slot.Name), Signature(0x20, 0, 0x11, result));
var baseGetter = Getter(typeof(Calendar));
var constructors = new Dictionary<Type, MemberReferenceHandle>();
foreach (var calendar in calendars)
{
    if (invalidCase && calendar != typeof(GregorianCalendar)) continue;
    var target = calendar.GetProperty(nameof(Calendar.AlgorithmType))!.GetMethod!;
    if (target.DeclaringType == typeof(Calendar) || !target.IsVirtual || !target.IsPublic ||
        !target.GetBaseDefinition().HasSameMetadataDefinitionAs(slot) ||
        target.GetParameters().Length != 0 || target.ReturnType != typeof(CalendarAlgorithmType))
        throw new InvalidDataException("Expected a virtual CalendarAlgorithmType getter.");
    var instance = wrongReceiver ? typeof(JulianCalendar) : calendar;
    var ctor = md.AddMemberReference(Ref(instance), Name(".ctor"), Signature(0x20, 0, 1));
    constructors.Add(instance, ctor);
    var getter = Getter(wrongOwner ? typeof(CultureInfo) : target.DeclaringType!);
    var inherited = calendar != target.DeclaringType ? Getter(calendar) : default;

    foreach (var variant in new[] { "Direct", "Virtual", "NullDirect", "NullVirtual", "BaseDirect", "BaseVirtual",
                                    "BaseNullDirect", "BaseNullVirtual", "InheritedDirect", "InheritedVirtual" })
    {
        if (invalidCase && variant != "Virtual" && (wrongOwner || variant != "BaseVirtual")) continue;
        if (variant.StartsWith("BaseNull") && calendar != typeof(GregorianCalendar)) continue;
        if (variant.StartsWith("Inherited") && inherited.IsNil) continue;
        bool useBase = variant.StartsWith("Base");
        bool nullVirtual = variant.EndsWith("NullVirtual");
        var declaration = useBase ? slot : target;
        var member = useBase ? baseGetter : variant.StartsWith("Inherited") ? inherited : getter;
        var name = calendar.Name + variant;
        var flow = new ControlFlowBuilder();
        var il = new InstructionEncoder(new BlobBuilder(), flow);
        var start = il.DefineLabel();
        var handler = il.DefineLabel();
        var end = il.DefineLabel();
        il.MarkLabel(start);
        il.LoadArgument(0);
        if (wrongReceiver && useBase)
            il.LoadString(md.GetOrAddUserString("not a calendar"));
        else if (variant.Contains("Null"))
            il.OpCode(ILOpCode.Ldnull);
        else
        {
            il.OpCode(ILOpCode.Newobj);
            il.Token(ctor);
        }
        int site = il.Offset;
        var call = variant.EndsWith("Virtual") ? ILOpCode.Callvirt : ILOpCode.Call;
        il.OpCode(call);
        il.Token(member);
        il.OpCode(ILOpCode.Xor);
        if (nullVirtual)
        {
            il.StoreLocal(0);
            il.Branch(ILOpCode.Leave_s, end);
            il.MarkLabel(handler);
            il.OpCode(ILOpCode.Pop);
            il.LoadArgument(0);
            il.LoadConstantI4(42);
            il.OpCode(ILOpCode.Xor);
            il.StoreLocal(0);
            il.Branch(ILOpCode.Leave_s, end);
            il.MarkLabel(end);
            il.LoadLocal(0);
            flow.AddCatchRegion(start, handler, handler, end, Ref(typeof(NullReferenceException)));
        }
        il.OpCode(ILOpCode.Ret);
        md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
            Name(name), Signature(0, 1, 8, 8), stream.AddMethodBody(il, 2, nullVirtual ? local : default),
            MetadataTokens.ParameterHandle(1));
        cases.Add((name, site, MetadataTokens.GetToken(member), call, declaration,
                   call == ILOpCode.Call ? declaration : target));
    }
}

if (!invalidCase)
{
    // Both opcodes share a single MemberRef. Each site runs twice in one
    // invocation, first with a Gregorian receiver and then with a Hijri one.
    const string name = "SharedSlot";
    var il = new InstructionEncoder(new BlobBuilder(), new ControlFlowBuilder());
    var loop = il.DefineLabel();
    var done = il.DefineLabel();
    var locals = md.AddStandaloneSignature(Signature(7, 3, 0x12,
        checked((byte)CodedIndex.TypeDefOrRef(Ref(typeof(Calendar)))), 8, 8));
    il.OpCode(ILOpCode.Newobj);
    il.Token(constructors[typeof(GregorianCalendar)]);
    il.StoreLocal(0);
    il.LoadArgument(0);
    il.StoreLocal(1);
    il.LoadConstantI4(0);
    il.StoreLocal(2);
    il.MarkLabel(loop);
    il.LoadLocal(1);
    il.LoadConstantI4(4);
    il.OpCode(ILOpCode.Mul);
    il.LoadLocal(0);
    int virtualSite = il.Offset;
    il.OpCode(ILOpCode.Callvirt);
    il.Token(baseGetter);
    il.OpCode(ILOpCode.Add);
    il.LoadLocal(0);
    int directSite = il.Offset;
    il.OpCode(ILOpCode.Call);
    il.Token(baseGetter);
    il.OpCode(ILOpCode.Xor);
    il.StoreLocal(1);
    il.LoadLocal(2);
    il.Branch(ILOpCode.Brtrue_s, done);
    il.LoadConstantI4(1);
    il.StoreLocal(2);
    il.OpCode(ILOpCode.Newobj);
    il.Token(constructors[typeof(HijriCalendar)]);
    il.StoreLocal(0);
    il.Branch(ILOpCode.Br_s, loop);
    il.MarkLabel(done);
    il.LoadLocal(1);
    il.OpCode(ILOpCode.Ret);
    md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static, MethodImplAttributes.IL,
        Name(name), Signature(0, 1, 8, 8), stream.AddMethodBody(il, 2, locals), MetadataTokens.ParameterHandle(1));
    int token = MetadataTokens.GetToken(baseGetter);
    foreach (var receiver in new[] { typeof(GregorianCalendar), typeof(HijriCalendar) })
    {
        var target = receiver.GetProperty(nameof(Calendar.AlgorithmType))!.GetMethod!;
        cases.Add((name, virtualSite, token, ILOpCode.Callvirt, slot, target));
        cases.Add((name, directSite, token, ILOpCode.Call, slot, slot));
    }
}

var pe = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(md), code,
    deterministicIdProvider: _ => new BlobContentId(id, 0));
var buffer = new BlobBuilder();
pe.Serialize(buffer);
var bytes = buffer.ToArray();
File.WriteAllBytes(entry + ".dll", bytes);
var type = Assembly.Load(bytes).GetType(entry, true)!;
if (wrongReceiver)
{
    // Reject this invalid IL by type identity without executing it on the reference VM.
    var test = cases.Single(item => item.Name == "GregorianCalendarVirtual");
    var method = type.GetMethod(test.Name)!;
    var body = method.GetMethodBody()!.GetILAsByteArray()!;
    var instance = method.Module.ResolveMethod(BinaryPrimitives.ReadInt32LittleEndian(body.AsSpan(2)))!;
    var getter = method.Module.ResolveMethod(test.Token)!;
    if (instance.DeclaringType != typeof(JulianCalendar) || getter.DeclaringType != typeof(GregorianCalendar) ||
        getter.DeclaringType.IsAssignableFrom(instance.DeclaringType))
        throw new InvalidDataException("Invalid receiver fixture changed.");
    var other = cases.Single(item => item.Name == "GregorianCalendarBaseVirtual");
    var otherMethod = type.GetMethod(other.Name)!;
    var otherBody = otherMethod.GetMethodBody()!.GetILAsByteArray()!;
    if (otherBody[1] != (byte)ILOpCode.Ldstr || typeof(Calendar).IsAssignableFrom(typeof(string)) ||
        !otherMethod.Module.ResolveMethod(other.Token)!.HasSameMetadataDefinitionAs(slot))
        throw new InvalidDataException("Invalid base receiver fixture changed.");
    Console.WriteLine("Incompatible calendar receiver.");
    return;
}
if (wrongResult || wrongOwner)
{
    // An unrelated owner or a second Int32-backed enum cannot bind to the getter.
    foreach (var test in cases)
    {
        var invalid = type.GetMethod(test.Name)!;
        try
        {
            invalid.CreateDelegate<Func<int, int>>()(0);
            throw new InvalidDataException("Mismatched getter unexpectedly executed.");
        }
        catch (MissingMethodException) { }
    }
    Console.WriteLine(wrongResult ? "Rejected mismatched enum return." : "Rejected unrelated getter owner.");
    return;
}
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
using var values = new StreamWriter("cases.tsv");
using var sites = new StreamWriter("sites.tsv");
var emitted = new HashSet<string>();
foreach (var test in cases)
{
    var method = type.GetMethod(test.Name)!;
    var body = method.GetMethodBody()!.GetILAsByteArray()!;
    var member = BinaryPrimitives.ReadInt32LittleEndian(body.AsSpan(test.Site + 1));
    if (member != test.Token || body[test.Site] != (byte)test.Call ||
        method.Module.ResolveMethod(member) is not MethodInfo resolved ||
        resolved.DeclaringType != test.Declaration.DeclaringType ||
        !resolved.HasSameMetadataDefinitionAs(test.Declaration))
        throw new InvalidDataException("Unexpected override target for " + test.Name);
    if (emitted.Add(test.Name))
    {
        var invoke = method.CreateDelegate<Func<int, int>>();
        values.WriteLine($"{entry}\t{test.Name}\t{string.Join('\t', inputs.Select(invoke))}");
    }
    sites.WriteLine($"{entry}::{test.Name}\tIL_{test.Site:X4}\t{(int)test.Call:X2}\t{member:X8}\t" +
        $"{entry}::{test.Name}\t{method.MetadataToken:X8}\t{test.Target.Module.ModuleVersionId:D}\t" +
        $"{test.Target.MetadataToken:X8}\t{test.Target.DeclaringType!.FullName}::{test.Target.Name}");
}
Console.WriteLine($"{Environment.Version} {emitted.Count} {emitted.Count * inputs.Length}");
