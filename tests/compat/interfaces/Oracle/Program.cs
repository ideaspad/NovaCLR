using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Buffers.Binary;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.Major != 10)
    throw new InvalidOperationException("Expected .NET 10");
Console.WriteLine(Environment.Version);
using var writer = new StreamWriter("rows.txt");
Type[] classes = typeof(IScore).Assembly.GetTypes().Where(t => t.IsClass && !t.IsAbstract).ToArray();
int slots = 0, mappings = 0, calls = 0;
foreach (Type face in new[] { typeof(IScore), typeof(IOther), typeof(IPair), typeof(IDefault),
                              typeof(IShadow), typeof(INoBody) })
{
    foreach (MethodInfo method in face.GetMethods())
    {
        var pairs = new List<string>();
        foreach (Type receiver in classes.Where(face.IsAssignableFrom))
        {
            InterfaceMapping map = receiver.GetInterfaceMap(face);
            int index = Array.IndexOf(map.InterfaceMethods, method);
            MethodInfo target = map.TargetMethods[index];
            pairs.Add($"{receiver.MetadataToken} {target.MetadataToken}");
            ++mappings;
        }
        writer.WriteLine($"M {method.MetadataToken} {pairs.Count} {string.Join(' ', pairs)}");
        ++slots;
    }
}
// Get the MemberRef from a real callvirt. Both closed slots have the same
// MethodDef, and their CLI parameter types both project onto an I4 stack slot.
foreach (var (site, face, pair) in new[] {
    (nameof(RebindSites.Unsigned), typeof(IChannel<uint>), typeof(PairBase)),
    (nameof(RebindSites.Signed), typeof(IChannel<int>), typeof(PairBase)),
    (nameof(RebindSites.TaggedUnsigned), typeof(ITaggedChannel<uint>), typeof(TaggedPair)),
    (nameof(RebindSites.TaggedSigned), typeof(ITaggedChannel<int>), typeof(TaggedPair))
})
{
    var caller = typeof(RebindSites).GetMethod(site)!;
    var il = caller.GetMethodBody()!.GetILAsByteArray()!;
    if (il.Length != 8 || il[2] != 0x6f || il[7] != 0x2a)
        throw new InvalidDataException("Expected a single callvirt");
    int member = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(3));
    var method = face.GetMethod("Choose")!;
    if ((member >> 24) != 10 || caller.Module.ResolveMethod(member) != method)
        throw new InvalidDataException("Expected a closed interface MemberRef");
    if (face == typeof(IChannel<int>))
    {
        var helper = typeof(InterfaceCases).GetMethod("UnsignedChoice", BindingFlags.NonPublic | BindingFlags.Static)!;
        var entry = typeof(InterfaceCases).GetMethod(nameof(InterfaceCases.ClosedUnsigned))!;
        var body = helper.GetMethodBody()!.GetILAsByteArray()!;
        if (body.Length != 8 || body[2] != 0x6f ||
            helper.Module.ResolveMethod(BinaryPrimitives.ReadInt32LittleEndian(body.AsSpan(3))) !=
                typeof(IChannel<uint>).GetMethod("Choose") ||
            face.IsAssignableFrom(typeof(UnsignedRoot)) || !face.IsAssignableFrom(typeof(BothChannels)))
            throw new InvalidDataException("Expected an unsigned-only abstract receiver");
        writer.WriteLine($"U {entry.MetadataToken} {helper.MetadataToken} {member}");
    }
    var pairs = new List<string>();
    foreach (Type receiver in classes.Where(face.IsAssignableFrom))
    {
        var map = receiver.GetInterfaceMap(face);
        var target = map.TargetMethods[Array.IndexOf(map.InterfaceMethods, method)];
        var instance = Activator.CreateInstance(receiver);
        object value = site == nameof(RebindSites.Unsigned) ? (object)42u : 42;
        if (!Equals(caller.Invoke(null, [instance, value]), target.Invoke(instance, [value])))
            throw new InvalidDataException("Interface call disagrees with the reflected target");
        pairs.Add($"{receiver.MetadataToken} {target.MetadataToken}");
    }
    writer.WriteLine($"G {pair.MetadataToken} {method.MetadataToken} {member} {pairs.Count} {string.Join(' ', pairs)}");
}
// Compare public class slots with the closed interface maps above. A
// protected newslot and its overrides must never become public targets.
const BindingFlags declared = BindingFlags.DeclaredOnly | BindingFlags.Instance |
                              BindingFlags.Public | BindingFlags.NonPublic;
foreach (Type owner in new[] { typeof(PairBase), typeof(NewAxis) })
{
    foreach (var slot in owner.GetMethods(declared).Where(m => m.IsPublic && m.IsVirtual))
    {
        var pairs = new List<string>();
        foreach (Type receiver in classes.Where(owner.IsAssignableFrom))
        {
            Type? current = receiver;
            MethodInfo? target = null;
            while (current != null && target == null)
            {
                target = current.GetMethods(declared).SingleOrDefault(m =>
                    m.IsVirtual && m.GetBaseDefinition() == slot.GetBaseDefinition());
                current = current.BaseType;
            }
            if (target == null || !target.IsPublic || target.IsAbstract)
                throw new InvalidDataException("Missing public class dispatch target");
            pairs.Add($"{receiver.MetadataToken} {target.MetadataToken}");
        }
        writer.WriteLine($"V {slot.MetadataToken} {pairs.Count} {string.Join(' ', pairs)}");
    }
}
foreach (Type owner in new[] { typeof(ScopedAxis), typeof(ScopedOverride) })
{
    var hidden = owner.GetMethods(declared).Single(m => m.IsFamily && m.IsVirtual);
    var original = typeof(PairBase).GetMethod("Choose", [typeof(int)])!;
    writer.WriteLine($"W {hidden.MetadataToken} {original.MetadataToken}");
}
foreach (MethodInfo method in typeof(InterfaceCases).GetMethods(BindingFlags.Static | BindingFlags.Public))
{
    var run = method.CreateDelegate<Func<int, int>>();
    foreach (int input in new[] { int.MinValue, -19, 0, 27, int.MaxValue })
    {
        writer.WriteLine($"I {method.Name} {input} {run(input)}");
        ++calls;
    }
}
if (slots != 7 || mappings != 65 || calls != 325)
    throw new InvalidOperationException($"Unexpected coverage {slots} {mappings} {calls}");
// A MethodDef with the same stack projection is not interchangeable with
// another closed target. Record both alternatives for each method.
foreach (var (prefix, definition) in new[] { ("Result", typeof(IRawResult<>)), ("Input", typeof(IRawInput<>)),
                                            ("Local", typeof(IEnumSlot<>)) })
{
    bool local = definition == typeof(IEnumSlot<>);
    Type receiver = local ? typeof(EnumReceiver) : typeof(RawReceiver);
    Type[] faces = local
        ? [typeof(IEnumSlot<int>), typeof(IEnumSlot<East.Mode>), typeof(IEnumSlot<West.Mode>)]
        : [definition.MakeGenericType(typeof(int)), definition.MakeGenericType(typeof(bool)),
                    prefix == "Result" ? typeof(IEnumResult<uint>) : typeof(IEnumInput<int>)];
    var targets = faces.Select(face => receiver.GetInterfaceMap(face).TargetMethods.Single()).ToArray();
    foreach (var (suffix, index) in new[] { ("Int", 0), (local ? "West" : "Enum", 2),
                                                (local ? "East" : "Flag", 1) })
    {
        var method = typeof(RawSlotCases).GetMethod(prefix + suffix)!;
        byte[] il = method.GetMethodBody()!.GetILAsByteArray()!;
        int offset = method.Name == nameof(RawSlotCases.InputFlag) ? 9 : 6;
        if (il.Length < offset + 6 || il[0] != 0x73 || il[5] != 0x02 || il[offset] != 0x6f)
            throw new InvalidDataException("Expected newobj, ldarg.0, optional Boolean conversion, callvirt");
        int member = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(offset + 1));
        var face = faces[index];
        if (member >> 24 != 10 || method.Module.ResolveMethod(member) != face.GetMethod("Read"))
            throw new InvalidDataException("Expected the exact closed Read slot");
        var run = method.CreateDelegate<Func<int, int>>();
        writer.Write($"R {method.Name} {member} {receiver.MetadataToken} {targets[index].MetadataToken}");
        foreach (var other in targets.Where(t => t != targets[index]))
            writer.Write($" {other.MetadataToken}");
        foreach (int x in new[] { int.MinValue, 0, 42, 43, int.MaxValue })
            writer.Write($" {x} {run(x)}");
        writer.WriteLine();
    }
}
foreach (int x in new[] { int.MinValue, 0, 42, 43, int.MaxValue })
    writer.WriteLine($"S {x} {RawSlotCases.Combined(x)}");
foreach (int x in new[] { int.MinValue, 0, 1, -1, int.MaxValue })
    writer.WriteLine($"E {x} {RawSlotCases.SwitchEnums(x)}");
Type[] codes = [typeof(CodeI1), typeof(CodeU1), typeof(CodeI2), typeof(CodeU2),
                typeof(CodeI4), typeof(CodeU4), typeof(CodeI8), typeof(CodeU8)];
for (int i = 0; i < codes.Length; ++i)
{
    var type = codes[i];
    var caller = typeof(EnumCases).GetMethod("Round" + type.Name[4..])!;
    var il = caller.GetMethodBody()!.GetILAsByteArray()!;
    var face = typeof(IEnumRound<>).MakeGenericType(type);
    var map = typeof(EnumRound).GetInterfaceMap(face);
    var other = typeof(EnumRound).GetInterfaceMap(typeof(IEnumRound<>).MakeGenericType(codes[i ^ 1]));
    int call = il.Length == 18 && il[5] == 0x25 ? 7
             : il.Length == 20 && il[5] == 0x0a && il[6] == 0x06 && il[7] == 0x06 ? 9 : -1;
    if (call < 0 || il[0] != 0x73 || il[call - 1] != 0x02 ||
        il[call] != 0x6f || il[call + 5] != 0x6f || il[call + 10] != 0x2a)
        throw new InvalidDataException("Expected two receiver loads and consecutive closed calls");
    int tag = (int)Type.GetTypeCode(Enum.GetUnderlyingType(type)) - 1; // SByte..UInt64 map to ECMA 4..11.
    writer.Write($"Y {caller.Name} {typeof(EnumRound).MetadataToken} {type.MetadataToken} {tag}");
    foreach (var (name, offset) in new[] { ("Encode", call), ("Decode", call + 5) })
    {
        int member = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(offset + 1));
        var method = face.GetMethod(name)!;
        if (member >> 24 != 10 || caller.Module.ResolveMethod(member) != method)
            throw new InvalidDataException("Expected the exact closed enum method");
        var target = map.TargetMethods[Array.IndexOf(map.InterfaceMethods, method)];
        var wrong = other.TargetMethods[Array.FindIndex(other.InterfaceMethods, m => m.Name == name)];
        writer.Write($" {member} {target.MetadataToken} {wrong.MetadataToken}");
    }
    var run = caller.CreateDelegate<Func<int, int>>();
    foreach (int x in new[] { int.MinValue, -65537, -32769, -129, -1, 0, 1, 127, 128, 255, 256, 32768, 65535, int.MaxValue })
        writer.Write($" {x} {run(x)}");
    writer.WriteLine();
}
var read = typeof(IDefault).GetMethod("Read")!;
Type[] structs = [typeof(ImplicitValue), typeof(ExplicitValue), typeof(DefaultValue), typeof(DerivedValue)];
foreach (Type value in structs)
{
    var map = value.GetInterfaceMap(typeof(IDefault));
    var target = map.TargetMethods[Array.IndexOf(map.InterfaceMethods, read)];
    var mode = target.DeclaringType == value ? "C" : "B";
    writer.WriteLine($"{mode} {read.MetadataToken} {value.MetadataToken} {target.MetadataToken}");
}
writer.WriteLine($"X {typeof(IScore).GetMethod("Score")!.MetadataToken} {structs[0].MetadataToken}");
foreach (Type branch in new[] { typeof(IAlternate), typeof(IAgain) })
{
    byte[] bytes = ReplaceMarker(branch);
    File.WriteAllBytes(branch.Name + ".dll", bytes);
    var assembly = Assembly.Load(bytes);
    var cases = assembly.GetType("InterfaceCases", true)!;
    Func<int, int> Entry(string name) => cases.GetMethod(name)!.CreateDelegate<Func<int, int>>();
    const int input = 42;
    foreach (string name in new[] { "Specific", "BoxDerived" })
    {
        var entry = Entry(name);
        try
        {
            entry(input);
            throw new InvalidOperationException($"Unexpected successful dispatch for {branch.Name}");
        }
        catch (Exception ex) when (ex.GetType() == (branch == typeof(IAlternate)
                   ? typeof(System.Runtime.AmbiguousImplementationException)
                   : typeof(EntryPointNotFoundException)))
        {
            int caught = Entry("CatchConflict")(input);
            int normal = Entry("Default")(input);
            writer.WriteLine($"F {name} {input} {ex.GetType().FullName} {caught} {normal} " +
                             $"{read.MetadataToken} {typeof(DerivedValue).MetadataToken}");
        }
    }
}
Console.WriteLine($"slots={slots} mappings={mappings} calls={calls} faults=4 constrained=2 boxing=2");

// Model replacing an unrelated marker with a second implementation, as may
// happen after separate compilation. Keep the method bodies and tokens fixed.
static byte[] ReplaceMarker(Type branch)
{
    byte[] bytes = File.ReadAllBytes(typeof(IScore).Assembly.Location);
    using var pe = new PEReader(new MemoryStream(bytes));
    var metadata = pe.GetMetadataReader();
    int width = metadata.GetTableRowSize(TableIndex.InterfaceImpl);
    if (width != 4) throw new InvalidOperationException("Expected small TypeDef and TypeDefOrRef indices");
    foreach (var receiver in new[] {typeof(Chosen), typeof(DerivedValue)})
    {
        var chosen = metadata.GetTypeDefinition((TypeDefinitionHandle)MetadataTokens.Handle(receiver.MetadataToken));
        var row = chosen.GetInterfaceImplementations().Single(h =>
            MetadataTokens.GetToken(metadata.GetInterfaceImplementation(h).Interface) == typeof(IMarker).MetadataToken);
        int offset = pe.PEHeaders.MetadataStartOffset + metadata.GetTableMetadataOffset(TableIndex.InterfaceImpl)
                     + (MetadataTokens.GetRowNumber(row) - 1) * width + 2;
        var coded = checked((ushort)((branch.MetadataToken & 0xffffff) << 2));
        BinaryPrimitives.WriteUInt16LittleEndian(bytes.AsSpan(offset), coded);
    }
    return bytes;
}
